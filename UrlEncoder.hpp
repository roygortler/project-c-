#ifndef URL_ENCODER_HPP
#define URL_ENCODER_HPP

#include <string>
#include <algorithm>

class UrlEncoder {
private:
    const std::string CHARSET = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";

public:
    std::string encode(long long num) {
        if (num == 0) return "0";
        std::string code = "";
        while (num > 0) {
            code += CHARSET[num % 62];
            num /= 62;
        }
        std::reverse(code.begin(), code.end());
        return code;
    }

    long long decode(const std::string& code) {
        long long num = 0;
        for (char c : code) {
            size_t pos = CHARSET.find(c);
            num = num * 62 + pos;
        }
        return num;
    }
};

#endif
