// Structured demangling of Itanium and Microsoft C++ names.
#ifndef PYDEMUMBLE_STRUCTURED_H
#define PYDEMUMBLE_STRUCTURED_H

#include "llvm/Demangle/Utility.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace pydemumble {
namespace structured {

// Bump this number when a tag value or a tuple layout changes.
constexpr int SchemaVersion = 1;

// The longest Microsoft name that we parse. MSVC and clang replace longer names with MD5 names.
constexpr size_t MaxMicrosoftLength = 4096;
// The longest demangled text of a name, in bytes.
constexpr size_t MaxTextLength = 500000;
// The maximum number of bytes that the output buffers of LLVM allocate for one name.
// LLVM prints text while it parses a Microsoft name, and a short name can demangle into gigabytes of text.
// The buffers of a name need several times the length of its text, because LLVM prints each nested template name
// of a Microsoft name again. Remember to raise this number if you raise `MaxTextLength`.
constexpr size_t MaxOutputBytes = 2u << 20;
// The longest Itanium name that we parse.
// The parsers and printers of LLVM recurse at most once per input byte, so this number bounds their stack use.
constexpr size_t MaxItaniumLength = 16384;

struct TagInfo {
  // Null in the entry that ends an enum.
  const char *Name;
  int Value;
};

struct EnumInfo {
  const char *Name;
  bool IsFlag;
  const TagInfo *Tags;
};

// Limits the output buffers of LLVM on the current thread to `MaxOutputBytes` until the end of the scope.
class OutputBudgetScope {
  llvm::itanium_demangle::OutputBudget Saved;

public:
  OutputBudgetScope() : Saved(llvm::itanium_demangle::outputBudget()) {
    llvm::itanium_demangle::outputBudget() = {MaxOutputBytes, false};
  }
  ~OutputBudgetScope() { llvm::itanium_demangle::outputBudget() = Saved; }
  OutputBudgetScope(const OutputBudgetScope &) = delete;
  OutputBudgetScope &operator=(const OutputBudgetScope &) = delete;

  // Returns true if LLVM dropped a part of its output in this scope.
  bool exhausted() const { return llvm::itanium_demangle::outputBudget().Exhausted; }
};

// The enums of tags.def. The entry with a null name ends the list.
extern const EnumInfo Enums[];

// Maps the AST nodes that we have walked for the current name to the tokens of their finished tuples.
class NodeMemo {
  struct Entry {
    const void *Node;
    uint64_t Context;
    size_t Token;
    uint32_t Generation;
  };
  std::vector<Entry> Table = std::vector<Entry>(64);
  uint32_t Generation = 1;
  size_t Used = 0;

  size_t slot(const void *Node, uint64_t Context) const {
    size_t H = (reinterpret_cast<uintptr_t>(Node) >> 4) * 0x9E3779B97F4A7C15ull + Context * 0xC2B2AE3D27D4EB4Full;
    return (H >> 32) & (Table.size() - 1);
  }

  void grow() {
    std::vector<Entry> Old(Table.size() * 2);
    Old.swap(Table);
    Used = 0;
    for (const Entry &E : Old)
      if (E.Generation == Generation)
        insert(E.Node, E.Context, E.Token);
  }

public:
  // Forgets every node. We call this before each name.
  void reset() {
    Used = 0;
    if (++Generation == 0) {
      Table.assign(Table.size(), Entry());
      Generation = 1;
    }
  }

  // `Context` distinguishes the walks of one node that can give different results.
  bool find(const void *Node, uint64_t Context, size_t &Token) const {
    for (size_t I = slot(Node, Context);; I = (I + 1) & (Table.size() - 1)) {
      const Entry &E = Table[I];
      if (E.Generation != Generation)
        return false;
      if (E.Node == Node && E.Context == Context) {
        Token = E.Token;
        return true;
      }
    }
  }

  void insert(const void *Node, uint64_t Context, size_t Token) {
    if ((Used + 1) * 2 > Table.size())
      grow();
    size_t I = slot(Node, Context);
    while (Table[I].Generation == Generation)
      I = (I + 1) & (Table.size() - 1);
    Table[I] = {Node, Context, Token, Generation};
    ++Used;
  }
};

// A tree of tuples, strings, integers, booleans and None, stored as a flat list of tokens in prefix order.
// The demanglers write the tree without the GIL, and the Python module turns the tree into objects later.
class Builder {
public:
  enum TokenKind : uint8_t { TK_None, TK_False, TK_True, TK_Int, TK_BigInt, TK_Str, TK_Tuple, TK_Ref };

  struct Token {
    TokenKind Kind;
    // The length of a string or the number of items of a tuple.
    uint32_t N;
    // The value of an integer, the offset of a string, or the slot of a tuple or a reference. Slot 0 means no slot.
    int64_t V;
  };

  struct Mark {
    size_t NumTokens;
    size_t NumChars;
    uint32_t NumSlots;
  };

  std::vector<Token> Tokens;
  std::vector<char> Chars;
  uint32_t NumSlots = 0;
  NodeMemo Memo;

  void none() { Tokens.push_back({TK_None, 0, 0}); }
  void boolean(bool V) { Tokens.push_back({V ? TK_True : TK_False, 0, 0}); }
  void integer(int64_t V) { Tokens.push_back({TK_Int, 0, V}); }
  // An integer given as decimal digits with an optional leading minus sign.
  void bigInteger(std::string_view Digits) { text(TK_BigInt, Digits); }
  void str(std::string_view S) { text(TK_Str, S); }
  void strOrNone(std::string_view S, bool Present) {
    if (Present)
      str(S);
    else
      none();
  }

  // Begins a tuple of N items. The caller must add exactly N items.
  void tuple(uint32_t N) { Tokens.push_back({TK_Tuple, N, 0}); }
  // Begins a tuple with an unknown number of items. The caller must pass the result to `close`.
  size_t open() {
    tuple(0);
    return Tokens.size() - 1;
  }
  void close(size_t At, uint32_t N) { Tokens[At].N = N; }

  size_t next() const { return Tokens.size(); }
  // Adds the object that the finished tuple at token `At` produces, so that both places share one object.
  void ref(size_t At) {
    Token &T = Tokens[At];
    if (T.V == 0)
      T.V = ++NumSlots;
    Tokens.push_back({TK_Ref, 0, T.V});
  }

  std::string_view view(const Token &T) const { return std::string_view(Chars.data() + T.V, T.N); }

  Mark mark() const { return {Tokens.size(), Chars.size(), NumSlots}; }
  void rollback(const Mark &M) {
    Tokens.resize(M.NumTokens);
    Chars.resize(M.NumChars);
    NumSlots = M.NumSlots;
  }
  void clear() { rollback({0, 0, 0}); }

private:
  void text(TokenKind K, std::string_view S) {
    Tokens.push_back({K, uint32_t(S.size()), int64_t(Chars.size())});
    Chars.insert(Chars.end(), S.begin(), S.end());
  }
};

// Appends the structured form of a mangled C++ name to `B`.
// Returns false and leaves `B` unchanged when `demangle()` of the Python module would not treat the name as an
// Itanium or a Microsoft name, or when the name exceeds a limit.
bool demangle(std::string_view Mangled, Builder &B);

// The two halves of `demangle`. They do not check for names of other languages.
bool demangleItanium(std::string_view Mangled, Builder &B);
bool demangleMicrosoft(std::string_view Mangled, Builder &B);

} // namespace structured
} // namespace pydemumble

#endif
