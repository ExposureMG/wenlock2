#pragma once
#include <string>

// Checks if the given text contains any filtered words/profanity.
// Text is normalized for case, symbols, and leetspeak numbers before matching.
bool contains_filtered_words(const std::string& input_text);
