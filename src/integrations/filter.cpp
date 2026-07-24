#include "integrations/filter.hpp"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <iostream>
#include <queue>
#include <string>
#include <vector>

namespace {

const int MAXS = 500;
const int MAXC = 26;

int out[MAXS];
int f[MAXS];
int g[MAXS][MAXC];

const std::vector<std::string> BANNED_WORDS = {
    "nigga",
    "nigger",
    "faggot",
    "fag"
};

int buildMatchingMachine(const std::vector<std::string>& arr) {
    memset(out, 0, sizeof out);
    memset(g, -1, sizeof g);

    int states = 1;
    int k = static_cast<int>(arr.size());

    for (int i = 0; i < k; ++i) {
        const std::string& word = arr[i];
        int currentState = 0;

        for (size_t j = 0; j < word.size(); ++j) {
            int ch = word[j] - 'a';
            if (ch < 0 || ch >= MAXC) continue;

            if (g[currentState][ch] == -1)
                g[currentState][ch] = states++;

            currentState = g[currentState][ch];
        }

        out[currentState] |= (1 << i);
    }

    for (int ch = 0; ch < MAXC; ++ch) {
        if (g[0][ch] == -1)
            g[0][ch] = 0;
    }

    memset(f, -1, sizeof f);
    std::queue<int> q;

    for (int ch = 0; ch < MAXC; ++ch) {
        if (g[0][ch] != 0) {
            f[g[0][ch]] = 0;
            q.push(g[0][ch]);
        }
    }

    while (!q.empty()) {
        int state = q.front();
        q.pop();

        for (int ch = 0; ch < MAXC; ++ch) {
            if (g[state][ch] != -1) {
                int failure = f[state];

                while (g[failure][ch] == -1)
                    failure = f[failure];

                failure = g[failure][ch];
                f[g[state][ch]] = failure;

                out[g[state][ch]] |= out[failure];
                q.push(g[state][ch]);
            }
        }
    }

    return states;
}

int findNextState(int currentState, char nextInput) {
    int answer = currentState;
    int ch = nextInput - 'a';
    if (ch < 0 || ch >= MAXC) return 0;

    while (g[answer][ch] == -1)
        answer = f[answer];

    return g[answer][ch];
}

bool static_initialized = false;

void init_machine() {
    if (!static_initialized) {
        buildMatchingMachine(BANNED_WORDS);
        static_initialized = true;
    }
}

std::string normalize_text(const std::string& input) {
    std::string normalized;
    normalized.reserve(input.size());

    for (char c : input) {
        unsigned char uc = static_cast<unsigned char>(c);
        char lower_c = static_cast<char>(std::tolower(uc));

        // Leetspeak normalization
        switch (lower_c) {
            case '4': case '@': case '^': lower_c = 'a'; break;
            case '3': case '&':           lower_c = 'e'; break;
            case '1': case '!': case '|': lower_c = 'i'; break;
            case '0':                     lower_c = 'o'; break;
            case '$': case '5':           lower_c = 's'; break;
            case '7': case '+':           lower_c = 't'; break;
            default: break;
        }

        // Only keep alphabetic characters
        if (lower_c >= 'a' && lower_c <= 'z') {
            normalized.push_back(lower_c);
        }
    }

    return normalized;
}

} // namespace

bool contains_filtered_words(const std::string& input_text) {
    init_machine();

    std::string normalized = normalize_text(input_text);
    if (normalized.empty()) return false;

    int currentState = 0;
    for (char c : normalized) {
        currentState = findNextState(currentState, c);
        if (out[currentState] != 0) {
            return true;
        }
    }

    return false;
}