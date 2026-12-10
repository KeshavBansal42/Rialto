#include <iostream>
#include <unordered_map>
#include "rialto/types.hpp"

int main() {
    std::cout << "Rialto opening...\n";

    std::unordered_map<rialto::OrderKey, rialto::Price, rialto::OrderKeyHash> prices;

    prices[{1,7}]=101;
    prices[{2,7}]=103;

    auto it = prices.find({1,7});
    if(it!=prices.end()) std::cout << it->second << std::endl;
    else std::cout << "Entry not found" << std::endl;

    it = prices.find({2,7});
    if(it!=prices.end()) std::cout << it->second << std::endl;
    else std::cout << "Entry not found" << std::endl;

    it = prices.find({2,6});
    if(it!=prices.end()) std::cout << it->second << std::endl;
    else std::cout << "Entry not found" << std::endl;
    
    return 0;
}