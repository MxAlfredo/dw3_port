// The Inspector's summary of a Digimon, partner or team in the words of the UI language, with the names of what it refers to (World Editor W4, S6): stat names,
// technique and item names, forms by name, counts in words, instead of the raw members of the file ("strength 44, defense ...", "6 tech betamon-pac...").
#ifndef DW3_STUDIO_CONTENT_NAMED_H
#define DW3_STUDIO_CONTENT_NAMED_H

#include <string>
#include <utility>
#include <vector>

#include "content_index.h"

// The rows (label, value) for a Digimon, partner or team entry; empty when the entry's file cannot be read (the generic summary then applies).
std::vector<std::pair<std::string, std::string>> contentNamedSummary(const ContentEntry &e, const ContentIndex &ix);

#endif
