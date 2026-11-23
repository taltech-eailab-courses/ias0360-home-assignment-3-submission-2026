#pragma once

namespace h3 {

struct DigitSequence {
    static constexpr int code[] = {2, 5, 1};
    static constexpr unsigned length = sizeof(code) / sizeof(code[0]);
    unsigned accepted = 0;

    bool enter(int predicted) {
        if (accepted < length && predicted == code[accepted]) {
            ++accepted;
        } else {
            accepted = predicted == code[0] ? 1 : 0;
        }
        return accepted == length;
    }
};

}
