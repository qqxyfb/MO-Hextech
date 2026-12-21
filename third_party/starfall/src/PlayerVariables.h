#pragma once
#include <map>
#include <string>
#include <string_view>

namespace PlayerVariables {
struct Variable {
    int initial=0;
    std::map<int,int> players;
    explicit Variable(int initialValue=0):initial(initialValue) {}
    int read(int house) const {
        auto it=players.find(house);
        return it==players.end()?initial:it->second;
    }
};
using Registry=std::map<std::string,Variable,std::less<>>;
inline Registry variables;
}
