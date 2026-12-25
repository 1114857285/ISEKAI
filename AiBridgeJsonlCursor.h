#pragma once
#include <cstdint>
#include <istream>
#include <limits>
#include <string>

namespace AiBridgeJsonl {
// Commit a line *only* through its actual newline in the observed snapshot.
// A concurrently appended suffix belongs to the next poll. EOF/IO errors are
// not truncation and must not advance/rewind a previously confirmed cursor.
template<class Visitor>
void ReadComplete(std::istream& in, uint64_t observedEnd, uint64_t& cursor, Visitor visit) {
    if(!in || observedEnd>static_cast<uint64_t>((std::numeric_limits<std::streamoff>::max)())) return;
    const uint64_t begin=observedEnd<cursor ? 0 : cursor;
    if(begin==observedEnd){cursor=begin;return;}
    in.seekg(static_cast<std::streamoff>(begin),std::ios::beg);
    if(!in)return;
    cursor=begin;
    std::string line;
    while(cursor<observedEnd && std::getline(in,line)) {
        // getline also returns true for a final unterminated fragment.
        if(in.eof() || line.size()>=observedEnd-cursor) break;
        cursor+=line.size()+1;
        visit(line);
    }
}
}
