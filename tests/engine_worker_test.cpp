#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include "rialto/engine_worker.hpp"
#include "rialto/journal/writer.hpp"
#include "rialto/spsc_queue.hpp"
#include "journal_test_support.hpp"

namespace {

bool testOrderReplies() {
    rialto::BoundedQueue<rialto::EngineCommand> commands(1);
    rialto::BoundedQueue<rialto::EngineReply> replies(1);
    constexpr rialto::OrderKey key{7, 1};
    constexpr std::uint64_t buy_sequence = 42;
    constexpr std::uint64_t cancel_sequence = 43;

    std::thread worker([&commands, &replies] {
        rialto::runEngineWorker(commands, replies);
    });
    const bool buy_submitted = commands.waitPush(rialto::EngineCommand{
        .client_id = key.client_id,
        .command_sequence = buy_sequence,
        .payload = rialto::NewLimitFields{key.order_id, 0, 100, 10},
    });
    const auto buy_reply = replies.waitPop();

    const bool cancel_submitted = commands.waitPush(rialto::EngineCommand{
        .client_id = key.client_id,
        .command_sequence = cancel_sequence,
        .payload = rialto::CancelFields{key.order_id},
    });
    commands.close();

    const auto cancel_reply = replies.waitPop();
    const auto end = replies.waitPop();
    worker.join();

    if (!buy_submitted || !buy_reply || buy_reply->client_id != key.client_id || buy_reply->order_id != key.order_id ||
        buy_reply->command_sequence != buy_sequence) {
        std::cerr << "Expected the buy reply to carry the submitted order key and sequence.\n";
        return false;
    }

    const auto* accepted = std::get_if<rialto::AcceptedLimitOrder>(&buy_reply->result);
    if (!accepted || !accepted->trades.empty() || !accepted->resting ||
        accepted->resting->key != key || accepted->resting->side != rialto::Side::Buy ||
        accepted->resting->price != 100 || accepted->resting->quantity != 10) {
        std::cerr << "Expected the worker to rest all 10 units of the buy at 100.\n";
        return false;
    }
    if (buy_reply->best_bid != 100 || buy_reply->resting_order_count != 1) {
        std::cerr << "Expected best bid 100 and one resting order after the buy.\n";
        return false;
    }

    if (!cancel_submitted || !cancel_reply || cancel_reply->client_id != key.client_id ||
        cancel_reply->order_id != key.order_id ||
        cancel_reply->command_sequence != cancel_sequence) {
        std::cerr << "Expected the cancel reply to carry the same order key and the cancel sequence.\n";
        return false;
    }

    const auto* cancelled = std::get_if<rialto::AcceptedCancelOrder>(&cancel_reply->result);
    if (!cancelled || cancelled->cancelled_quantity != 10) {
        std::cerr << "Expected the worker to cancel all 10 units.\n";
        return false;
    }
    if (cancel_reply->best_bid || cancel_reply->resting_order_count != 0) {
        std::cerr << "Expected no best bid and zero resting orders after the cancellation.\n";
        return false;
    }

    if (end) {
        std::cerr << "Expected std::nullopt after draining the worker's reply queue.\n";
        return false;
    }
    return true;
}

bool testDrainsSpscCommands() {
    rialto::SpscQueue<rialto::EngineCommand> commands{2};
    rialto::BoundedQueue<rialto::EngineReply> replies{1};
    constexpr rialto::OrderKey key{7, 1};
    constexpr rialto::LimitOrder expected_order{key, rialto::Side::Buy, 100, 10};
    if (!commands.tryPush({key.client_id, 1, rialto::NewLimitFields{key.order_id, 0, 100, 10}}) ||
        !commands.tryPush({key.client_id, 2, rialto::CancelFields{key.order_id}})) {
        std::cerr << "Expected both commands to fit in the SPSC queue.\n";
        return false;
    }
    // Close before starting the worker so both commands are pending at shutdown.
    commands.close();

    auto status = rialto::EngineWorkerStatus::Completed;
    std::thread worker([&] { status = rialto::runEngineWorker(commands, replies); });
    const auto buy_reply = replies.waitPop();
    const auto cancel_reply = replies.waitPop();
    const auto end = replies.waitPop();
    worker.join();

    const auto* buy = buy_reply ? std::get_if<rialto::AcceptedLimitOrder>(&buy_reply->result) : nullptr;
    if (!buy || buy->resting != expected_order || buy_reply->command_sequence != 1 ||
        buy_reply->best_bid != 100 || buy_reply->resting_order_count != 1) {
        std::cerr << "Expected the SPSC buy to rest all 10 units at 100.\n";
        return false;
    }
    const auto* cancel = cancel_reply ? std::get_if<rialto::AcceptedCancelOrder>(&cancel_reply->result) : nullptr;
    if (!cancel || cancel->cancelled_quantity != 10 || cancel_reply->client_id != key.client_id ||
        cancel_reply->order_id != key.order_id || cancel_reply->command_sequence != 2 ||
        cancel_reply->best_bid || cancel_reply->resting_order_count != 0) {
        std::cerr << "Expected the next reply to cancel all 10 units and empty the book.\n";
        return false;
    }
    if (end || status != rialto::EngineWorkerStatus::Completed) {
        std::cerr << "Expected the worker to close the reply queue and exit successfully.\n";
        return false;
    }
    return true;
}

bool testSnapshotBetweenBuyAndCancel() {
    rialto::BoundedQueue<rialto::EngineCommand> commands(3);
    rialto::BoundedQueue<rialto::EngineReply> replies(1);
    constexpr rialto::OrderKey key{7, 1};
    constexpr rialto::ClientId observer_id = 8;
    const rialto::EngineCommand submitted[] = {
        {key.client_id, 1, rialto::NewLimitFields{key.order_id, 0, 100, 10}},
        {observer_id, 2, rialto::SnapshotRequest{1}},
        {key.client_id, 3, rialto::CancelFields{key.order_id}},
    };
    for (const auto& command : submitted) {
        if (!commands.tryPush(command)) {
            std::cerr << "Expected the buy, snapshot request, and cancel to fit in the command queue.\n";
            return false;
        }
    }
    commands.close();

    std::thread worker([&commands, &replies] {
        rialto::runEngineWorker(commands, replies);
    });
    const auto buy_reply = replies.waitPop();
    const auto snapshot_reply = replies.waitPop();
    const auto cancel_reply = replies.waitPop();
    const auto end = replies.waitPop();
    worker.join();

    if (!buy_reply || buy_reply->command_sequence != 1 ||
        !std::holds_alternative<rialto::AcceptedLimitOrder>(buy_reply->result) ||
        !snapshot_reply || snapshot_reply->command_sequence != 2 || snapshot_reply->client_id != observer_id ||
        snapshot_reply->order_id || !cancel_reply || cancel_reply->command_sequence != 3 || end) {
        std::cerr << "Expected replies in buy, snapshot, and cancel order, then an empty reply queue.\n";
        return false;
    }

    const auto* cancelled = std::get_if<rialto::AcceptedCancelOrder>(&cancel_reply->result);
    if (!cancelled || cancelled->cancelled_quantity != 10 || cancel_reply->resting_order_count != 0 ||
        cancel_reply->best_bid) {
        std::cerr << "Expected the cancel to remove all 10 units and empty the book.\n";
        return false;
    }

    const auto* snapshot = std::get_if<rialto::BookSnapshot>(&snapshot_reply->result);
    if (!snapshot || snapshot->bids != std::vector<rialto::BookLevel>{{100, 10}} || !snapshot->asks.empty()) {
        std::cerr << "Expected the earlier snapshot to still show the bid of 10 at 100 after cancellation.\n";
        return false;
    }
    return true;
}

bool testJournalsAcceptedAndRejectedCommands(const std::filesystem::path& path) {
    constexpr rialto::ClientId client_id = 2;
    constexpr std::array submitted{
        rialto::EngineCommand{client_id, 42, rialto::NewLimitFields{7, 0, 100, 10}},
        rialto::EngineCommand{client_id, 43, rialto::NewLimitFields{8, 0, 100, 0}},
    };
    auto journal = rialto::journal::JournalWriter::create(path);
    if (!journal) {
        std::cerr << "Could not open the worker's journal.\n";
        return false;
    }

    rialto::BoundedQueue<rialto::EngineCommand> commands(2);
    rialto::BoundedQueue<rialto::EngineReply> replies(1);
    if (!commands.tryPush(submitted[0]) || !commands.tryPush(submitted[1])) {
        std::cerr << "Could not queue both limit commands.\n";
        return false;
    }
    commands.close();

    auto status = rialto::EngineWorkerStatus::Completed;
    std::thread worker([&commands, &replies, &status, writer = std::move(journal)]() mutable {
        status = rialto::runEngineWorker(commands, replies, std::move(writer));
    });
    const auto first = replies.waitPop();
    const auto second = replies.waitPop();
    const auto end = replies.waitPop();
    worker.join();

    if (status != rialto::EngineWorkerStatus::Completed || end) {
        std::cerr << "Expected the worker to flush the journal and close the reply queue after both commands.\n";
        return false;
    }
    const auto* accepted = first ? std::get_if<rialto::AcceptedLimitOrder>(&first->result) : nullptr;
    if (!accepted || !accepted->resting || accepted->resting->quantity != 10 || accepted->resting->price != 100 ||
        first->command_sequence != 42 || first->client_id != client_id || first->order_id != 7) {
        std::cerr << "Expected command 42 to rest the buy of 10 at 100.\n";
        return false;
    }
    const auto* rejected = second ? std::get_if<rialto::OrderRejection>(&second->result) : nullptr;
    if (!rejected || *rejected != rialto::OrderRejection::InvalidOrder || second->command_sequence != 43 ||
        second->client_id != client_id || second->order_id != 8) {
        std::cerr << "Expected command 43 to reject the zero-quantity buy.\n";
        return false;
    }

    std::ifstream file(path, std::ios::binary);
    if (!rialto::test::readJournalHeader(file)) {
        std::cerr << "Expected a complete journal header after the worker joined.\n";
        return false;
    }
    for (const auto& command : submitted) {
        const auto decoded = rialto::test::readJournalRecord(file);
        const auto* order = decoded ? std::get_if<rialto::NewLimitFields>(&decoded->payload) : nullptr;
        const auto& expected = std::get<rialto::NewLimitFields>(command.payload);
        if (!order || decoded->command_sequence != command.command_sequence || decoded->client_id != command.client_id ||
            order->order_id != expected.order_id || order->wire_side != expected.wire_side ||
            order->price_ticks != expected.price_ticks || order->quantity != expected.quantity) {
            std::cerr << "Expected the journal to preserve command " << command.command_sequence << " in order.\n";
            return false;
        }
    }
    if (file.peek() != std::ifstream::traits_type::eof() || !file.eof() || file.bad()) {
        std::cerr << "Expected the worker's journal to contain exactly two commands.\n";
        return false;
    }
    return true;
}

bool testStopsWhenJournalAppendFails(const std::filesystem::path& path) {
    auto journal = rialto::journal::JournalWriter::create(path);
    if (!journal || !journal->close()) {
        std::cerr << "Could not prepare a closed journal writer.\n";
        return false;
    }
    rialto::BoundedQueue<rialto::EngineCommand> commands(1);
    rialto::BoundedQueue<rialto::EngineReply> replies(1);
    const rialto::EngineCommand buy{2, 42, rialto::NewLimitFields{7, 0, 100, 10}};
    if (!commands.tryPush(buy)) {
        std::cerr << "Could not queue the buy for the journal failure test.\n";
        return false;
    }

    const auto status = rialto::runEngineWorker(commands, replies, std::move(journal));
    if (status != rialto::EngineWorkerStatus::JournalAppendFailed || commands.tryPush(buy) || replies.waitPop()) {
        std::cerr << "Expected the append failure to close both queues before the buy was processed.\n";
        return false;
    }
    return true;
}

} // namespace

int main() {
    const bool order_replies_passed = testOrderReplies();
    const bool spsc_commands_passed = testDrainsSpscCommands();
    const bool snapshot_passed = testSnapshotBetweenBuyAndCancel();
    const bool journal_passed = rialto::test::withTemporaryJournalPath(testJournalsAcceptedAndRejectedCommands);
    const bool journal_failure_passed = rialto::test::withTemporaryJournalPath(testStopsWhenJournalAppendFails);
    const bool passed =
        order_replies_passed && spsc_commands_passed && snapshot_passed && journal_passed && journal_failure_passed;
    return passed ? 0 : 1;
}
