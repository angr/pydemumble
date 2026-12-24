// Structured view of the AST of LLVM's Itanium demangler.
//
// The AST of LLVM loses some facts, and this file works around the losses as follows.
// - A builtin type is a NameType string. We tell builtin types apart from class names with a list of spellings.
// - The parser reads the offsets of a thunk and drops them. We read the offsets again from the mangled name.
// - A pack expansion is only expanded when LLVM prints it. We expand packs in the same way as the printer.

#include "structured.h"
#include "tags.h"

#include "llvm/Demangle/ItaniumDemangle.h"
#include "llvm/Demangle/Utility.h"

#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <limits>
#include <new>
#include <string>
#include <string_view>
#include <type_traits>

namespace sd = pydemumble::structured;
using namespace llvm::itanium_demangle;

namespace {

// The maximum nesting of the recursive parser functions.
constexpr unsigned MaxParseDepth = 1024;
// The maximum number of consecutive "Tt" and "Tp" codes in a name.
constexpr unsigned MaxTemplateParamDeclRun = 64;
// The maximum nesting of types and names that we walk.
constexpr unsigned MaxDepth = 400;
// The maximum number of types that we walk for one name. Pack expansions can multiply types.
constexpr unsigned MaxTypes = 100000;
// The maximum number of bytes of text that we emit for one name.
constexpr size_t MaxChars = 4u << 20;
// The maximum estimated number of bytes that LLVM prints for one name.
constexpr uint64_t MaxWeight = 4u << 20;
// The maximum nesting of the nodes that LLVM prints for one name.
constexpr uint64_t MaxPrintDepth = 2048;

// The bump allocator of ItaniumDemangle.cpp, which LLVM does not export.
class BumpAlloc {
  struct BlockMeta {
    BlockMeta *Next;
    size_t Current;
  };
  static constexpr size_t AllocSize = 4096;
  static constexpr size_t UsableAllocSize = AllocSize - sizeof(BlockMeta);
  alignas(long double) char InitialBuffer[AllocSize];
  BlockMeta *BlockList = nullptr;

  void grow() {
    char *NewMeta = static_cast<char *>(std::malloc(AllocSize));
    if (NewMeta == nullptr)
      std::terminate();
    BlockList = new (NewMeta) BlockMeta{BlockList, 0};
  }

  void *allocateMassive(size_t NBytes) {
    NBytes += sizeof(BlockMeta);
    BlockMeta *NewMeta = reinterpret_cast<BlockMeta *>(std::malloc(NBytes));
    if (NewMeta == nullptr)
      std::terminate();
    BlockList->Next = new (NewMeta) BlockMeta{BlockList->Next, 0};
    return static_cast<void *>(NewMeta + 1);
  }

public:
  BumpAlloc() : BlockList(new (InitialBuffer) BlockMeta{nullptr, 0}) {}

  void *allocate(size_t N) {
    N = (N + 15u) & ~15u;
    if (N + BlockList->Current >= UsableAllocSize) {
      if (N > UsableAllocSize)
        return allocateMassive(N);
      grow();
    }
    BlockList->Current += N;
    return static_cast<void *>(reinterpret_cast<char *>(BlockList + 1) + BlockList->Current - N);
  }

  void reset() {
    while (BlockList) {
      BlockMeta *Tmp = BlockList;
      BlockList = BlockList->Next;
      if (reinterpret_cast<char *>(Tmp) != InitialBuffer)
        std::free(Tmp);
    }
    BlockList = new (InitialBuffer) BlockMeta{nullptr, 0};
  }

  ~BumpAlloc() { reset(); }
};

// What printing a node costs. We keep one record in front of each node.
struct alignas(16) NodeStats {
  // An upper bound of the number of bytes that the node prints.
  uint64_t Weight;
  // The number of forward template references that the node prints. A forward template reference is resolved
  // after its creation, so `Weight` and `Depth` do not include what the reference stands for.
  uint64_t ForwardRefs;
  // The nesting of the node.
  uint32_t Depth;
  // The size of the largest parameter pack below the node.
  uint32_t MaxPack;
};

const NodeStats &statsOf(const Node *N) { return reinterpret_cast<const NodeStats *>(N)[-1]; }

uint64_t saturatingAdd(uint64_t A, uint64_t B) { return A + B < A ? ~uint64_t(0) : A + B; }

uint64_t saturatingMul(uint64_t A, uint64_t B) { return B != 0 && A > ~uint64_t(0) / B ? ~uint64_t(0) : A * B; }

// An allocator that computes the NodeStats of each node from the children that the parser passes to the
// constructor of the node. The printer of LLVM prints a shared node once per use, so a short name can print
// an exponential amount of text. These records let us reject such a name before we print it.
class NodeAlloc {
  // The bytes that a node can print on its own, such as keywords, punctuation and string literals.
  static constexpr uint64_t OwnWeight = 80;
  // The pack size that we assume for an expansion whose pack is behind a forward template reference.
  static constexpr uint32_t AssumedPack = 64;
  static constexpr size_t MaxForwardRefs = 64;

  BumpAlloc Alloc;
  const ForwardTemplateReference *Forward[MaxForwardRefs];
  size_t NumForward = 0;
  uint32_t LargestPack = 0;
  bool AssumedPackUsed = false;

  template <typename A> static void account(NodeStats &S, const A &Arg) {
    if constexpr (std::is_convertible_v<A, const Node *>) {
      if (const Node *Child = Arg)
        accountChild(S, statsOf(Child));
    } else if constexpr (std::is_same_v<A, NodeArray>) {
      for (const Node *Child : Arg)
        if (Child)
          accountChild(S, statsOf(Child));
    } else if constexpr (std::is_same_v<A, std::string_view>) {
      S.Weight = saturatingAdd(S.Weight, Arg.size());
    }
  }

  static void accountChild(NodeStats &S, const NodeStats &C) {
    S.Weight = saturatingAdd(S.Weight, C.Weight);
    S.ForwardRefs = saturatingAdd(S.ForwardRefs, C.ForwardRefs);
    if (C.Depth > S.Depth)
      S.Depth = C.Depth;
    if (C.MaxPack > S.MaxPack)
      S.MaxPack = C.MaxPack;
  }

  // The printer prints the child of a pack expansion once per pack element.
  void expansion(NodeStats &S, const Node *Child) {
    const NodeStats &C = statsOf(Child);
    uint64_t Times = C.MaxPack ? C.MaxPack : 1;
    if (C.ForwardRefs && Times < AssumedPack) {
      Times = AssumedPack;
      AssumedPackUsed = true;
    }
    S.Weight = saturatingAdd(OwnWeight, saturatingMul(Times, saturatingAdd(C.Weight, 2)));
    S.ForwardRefs = saturatingMul(Times, C.ForwardRefs);
  }

public:
  // The length of the mangled name. A base name is never longer.
  uint64_t InputLength = ~uint64_t(0);

  void reset() {
    Alloc.reset();
    NumForward = 0;
    LargestPack = 0;
    AssumedPackUsed = false;
  }

  template <typename T, typename... Args> T *makeNode(Args &&...args) {
    char *Memory = static_cast<char *>(Alloc.allocate(sizeof(NodeStats) + sizeof(T)));
    NodeStats &S = *new (Memory) NodeStats{OwnWeight, 0, 0, 0};
    (account(S, args), ...);
    ++S.Depth;
    T *N = new (Memory + sizeof(NodeStats)) T(std::forward<Args>(args)...);
    if constexpr (std::is_same_v<T, ParameterPack>) {
      // The printer prints one element of a pack at a time.
      NodeArray Elements;
      N->match([&](NodeArray A) { Elements = A; });
      S.Weight = OwnWeight;
      for (const Node *Child : Elements)
        if (Child && saturatingAdd(OwnWeight, statsOf(Child).Weight) > S.Weight)
          S.Weight = saturatingAdd(OwnWeight, statsOf(Child).Weight);
      if (Elements.size() > S.MaxPack)
        S.MaxPack = uint32_t(Elements.size());
      if (S.MaxPack > LargestPack)
        LargestPack = S.MaxPack;
    } else if constexpr (std::is_same_v<T, ParameterPackExpansion>) {
      expansion(S, N->getChild());
    } else if constexpr (std::is_same_v<T, SizeofParamPackExpr>) {
      const Node *Pack = nullptr;
      N->match([&](const Node *P) { Pack = P; });
      expansion(S, Pack);
      ++S.Depth;
    } else if constexpr (std::is_same_v<T, CtorDtorName>) {
      // The printer only prints the base name of the class.
      if (S.Weight > saturatingAdd(OwnWeight, InputLength))
        S.Weight = saturatingAdd(OwnWeight, InputLength);
    } else if constexpr (std::is_same_v<T, ForwardTemplateReference>) {
      S.ForwardRefs = 1;
      if (NumForward < MaxForwardRefs)
        Forward[NumForward] = N;
      ++NumForward;
    }
    return N;
  }

  void *allocateNodeArray(size_t sz) { return Alloc.allocate(sizeof(Node *) * sz); }

  // Returns true if printing `Root` stays within `MaxWeight` bytes and `MaxPrintDepth` levels. Returns false
  // otherwise.
  bool isPrintable(const Node *Root) const {
    const NodeStats &S = statsOf(Root);
    uint64_t Weight = S.Weight, ForwardRefs = S.ForwardRefs, Depth = S.Depth;
    if (NumForward > MaxForwardRefs || (AssumedPackUsed && LargestPack > AssumedPack))
      return false;
    for (size_t I = 0; I < NumForward; ++I) {
      if (const Node *Target = Forward[I]->Ref) {
        const NodeStats &T = statsOf(Target);
        Weight = T.Weight > Weight ? T.Weight : Weight;
        ForwardRefs = T.ForwardRefs > ForwardRefs ? T.ForwardRefs : ForwardRefs;
        Depth = T.Depth > Depth ? T.Depth : Depth;
      }
    }
    // A path of the printer goes through each forward template reference at most once.
    // `Weight` and `ForwardRefs` are now the maxima over the root and the targets of the references.
    uint64_t Total = Weight;
    for (size_t I = 0; I < NumForward && Total <= MaxWeight; ++I)
      Total = saturatingAdd(Weight, saturatingMul(ForwardRefs, Total));
    return Total <= MaxWeight && saturatingMul(Depth, NumForward + 1) <= MaxPrintDepth;
  }
};

// A parser that fails on deeply nested names. The parser of LLVM has no recursion limit.
class Parser : public AbstractManglingParser<Parser, NodeAlloc> {
  using Base = AbstractManglingParser<Parser, NodeAlloc>;
  unsigned Depth = 0;

  struct DepthGuard {
    unsigned &D;
    explicit DepthGuard(unsigned &D_) : D(D_) { ++D; }
    ~DepthGuard() { --D; }
    bool ok() const { return D <= MaxParseDepth; }
  };

public:
  using Base::Base;

  // Every recursion cycle of the parser that uses one input byte per level goes through one of these functions.
  // Remember to check the cycles again when you update the vendored LLVM.
  Node *parseType() {
    DepthGuard G(Depth);
    return G.ok() ? Base::parseType() : nullptr;
  }
  Node *parseExpr() {
    DepthGuard G(Depth);
    return G.ok() ? Base::parseExpr() : nullptr;
  }
  Node *parseEncoding(bool ParseParams = true) {
    DepthGuard G(Depth);
    return G.ok() ? Base::parseEncoding(ParseParams) : nullptr;
  }
  Node *parseName(NameState *State = nullptr) {
    DepthGuard G(Depth);
    return G.ok() ? Base::parseName(State) : nullptr;
  }
  Node *parseTemplateArg() {
    DepthGuard G(Depth);
    return G.ok() ? Base::parseTemplateArg() : nullptr;
  }
  Node *parseBracedExpr() {
    DepthGuard G(Depth);
    return G.ok() ? Base::parseBracedExpr() : nullptr;
  }
  Node *parseQualifiedType() {
    DepthGuard G(Depth);
    return G.ok() ? Base::parseQualifiedType() : nullptr;
  }
};

bool startsWith(std::string_view S, std::string_view Prefix) { return S.substr(0, Prefix.size()) == Prefix; }

// `parseTemplateParamDecl` calls itself directly for each "Tt" and "Tp", so `Parser` cannot limit this recursion.
// We reject the names with a long run of these codes before we parse them.
bool hasLongTemplateParamDeclRun(std::string_view S) {
  for (size_t I = 0; I + 1 < S.size(); ++I) {
    size_t Run = 0;
    while (I + 1 < S.size() && S[I] == 'T' && (S[I + 1] == 't' || S[I + 1] == 'p')) {
      if (++Run > MaxTemplateParamDeclRun)
        return true;
      I += 2;
    }
  }
  return false;
}

int qualifiers(unsigned Q) {
  int R = 0;
  if (Q & QualConst)
    R |= int(sd::Qualifier::CONST);
  if (Q & QualVolatile)
    R |= int(sd::Qualifier::VOLATILE);
  if (Q & QualRestrict)
    R |= int(sd::Qualifier::RESTRICT);
  return R;
}

bool isBuiltin(std::string_view S) {
  static const char *const Names[] = {
      "void",        "wchar_t",        "bool",          "char",       "signed char",        "unsigned char",
      "short",       "unsigned short", "int",           "unsigned int", "long",             "unsigned long",
      "long long",   "unsigned long long", "__int128",  "unsigned __int128", "float",       "double",
      "long double", "__float128",     "...",           "decimal64",  "decimal128",         "decimal32",
      "half",        "std::bfloat16_t", "char32_t",     "char16_t",   "char8_t",            "auto",
      "decltype(auto)", "std::nullptr_t"};
  for (const char *N : Names)
    if (S == N)
      return true;
  return S.find("_Accum") != S.npos || S.find("_Fract") != S.npos;
}

// Parses a non-negative decimal number that fits in 18 digits.
bool decimal(std::string_view Digits, int64_t &V) {
  if (Digits.empty() || Digits.size() > 18)
    return false;
  V = 0;
  for (char C : Digits) {
    if (!isdigit(static_cast<unsigned char>(C)))
      return false;
    V = V * 10 + (C - '0');
  }
  return true;
}

bool isOperatorName(std::string_view S) {
  return S.size() > 8 && startsWith(S, "operator") && !(isalnum(static_cast<unsigned char>(S[8])) || S[8] == '_');
}

struct SpecialKind {
  const char *Prefix;
  sd::SymbolKind Kind;
};

const SpecialKind SpecialKinds[] = {
    {"vtable for ", sd::SymbolKind::VTABLE},
    {"VTT for ", sd::SymbolKind::VTT},
    {"typeinfo for ", sd::SymbolKind::TYPEINFO},
    {"typeinfo name for ", sd::SymbolKind::TYPEINFO_NAME},
    {"non-virtual thunk to ", sd::SymbolKind::NON_VIRTUAL_THUNK},
    {"virtual thunk to ", sd::SymbolKind::VIRTUAL_THUNK},
    {"covariant return thunk to ", sd::SymbolKind::COVARIANT_THUNK},
    {"guard variable for ", sd::SymbolKind::GUARD_VARIABLE},
    {"thread-local initialization routine for ", sd::SymbolKind::TLS_INIT},
    {"thread-local wrapper routine for ", sd::SymbolKind::TLS_WRAPPER},
    {"reference temporary for ", sd::SymbolKind::REFERENCE_TEMPORARY},
};

bool isThunk(sd::SymbolKind K) {
  return K == sd::SymbolKind::NON_VIRTUAL_THUNK || K == sd::SymbolKind::VIRTUAL_THUNK ||
         K == sd::SymbolKind::COVARIANT_THUNK;
}

// Parses a <call-offset> of a thunk. `B` is only set for a virtual offset.
bool callOffset(std::string_view &S, int64_t &A, int64_t &B, bool &Virtual) {
  auto Number = [&](int64_t &V) {
    bool Negative = !S.empty() && S[0] == 'n';
    if (Negative)
      S.remove_prefix(1);
    if (S.empty() || !isdigit(static_cast<unsigned char>(S[0])))
      return false;
    V = 0;
    size_t Digits = 0;
    while (!S.empty() && isdigit(static_cast<unsigned char>(S[0]))) {
      if (++Digits > 18)
        return false;
      V = V * 10 + (S[0] - '0');
      S.remove_prefix(1);
    }
    if (Negative)
      V = -V;
    if (S.empty() || S[0] != '_')
      return false;
    S.remove_prefix(1);
    return true;
  };
  if (S.empty() || (S[0] != 'h' && S[0] != 'v'))
    return false;
  Virtual = S[0] == 'v';
  S.remove_prefix(1);
  if (!Number(A))
    return false;
  return !Virtual || Number(B);
}

class Walker {
  static constexpr unsigned NoPack = std::numeric_limits<unsigned>::max();

  sd::Builder &B;
  OutputBuffer Scratch;
  size_t CharsStart;
  unsigned PackIdx = NoPack;
  unsigned PackMax = NoPack;
  unsigned Types = 0;
  unsigned Depth = 0;
  bool Failed = false;

  struct DepthGuard {
    Walker &W;
    explicit DepthGuard(Walker &W_) : W(W_) {
      if (++W.Depth > MaxDepth)
        W.Failed = true;
    }
    ~DepthGuard() { --W.Depth; }
  };

  // What we learn about a qualified name while we walk its components.
  struct NameInfo {
    sd::ComponentKind Last = sd::ComponentKind::NONE;
    // The component before the last component is a closure type.
    bool InLambda = false;
    bool LastIsLambda = false;
    bool LastIsCallOperator = false;
    uint32_t Count = 0;
  };

  // The result is only valid until the next call.
  std::string_view text(const Node *N) {
    Scratch.setCurrentPosition(0);
    print(N);
    return Scratch;
  }

  // Appends the text of a node to `Scratch`.
  void print(const Node *N) {
    Scratch.CurrentPackIndex = PackIdx;
    Scratch.CurrentPackMax = PackMax;
    Scratch.TemplateTracker.ParenDepth = 0;
    Scratch.TemplateTracker.InsideTemplate = false;
    N->print(Scratch);
  }

  void str(std::string_view S) {
    B.str(S);
    if (B.Chars.size() - CharsStart > MaxChars)
      Failed = true;
  }

  static NodeArray packElements(const Node *N) {
    NodeArray Elements;
    static_cast<const ParameterPack *>(N)->match([&](NodeArray A) { Elements = A; });
    return Elements;
  }

  // Looks through the nodes that only forward to another node.
  const Node *resolve(const Node *N) const {
    for (int I = 0; I < 64 && N; ++I) {
      switch (N->getKind()) {
      case Node::KForwardTemplateReference:
        N = static_cast<const ForwardTemplateReference *>(N)->Ref;
        continue;
      case Node::KTemplateParamQualifiedArg:
        static_cast<const TemplateParamQualifiedArg *>(N)->match([&](Node *, Node *Arg) { N = Arg; });
        continue;
      case Node::KParameterPack: {
        NodeArray Elements = packElements(N);
        // LLVM prints the first element when the pack is not inside an expansion.
        unsigned Idx = PackIdx == NoPack ? 0 : PackIdx;
        if (Idx >= Elements.size())
          return N;
        N = Elements[Idx];
        continue;
      }
      default:
        break;
      }
      break;
    }
    return N;
  }

  // Calls `F` for each node that a template argument or a parameter stands for after pack expansion.
  template <class Fn> void expand(const Node *E, Fn F) {
    DepthGuard G(*this);
    if (Failed)
      return;
    if (E->getKind() == Node::KForwardTemplateReference || E->getKind() == Node::KTemplateParamQualifiedArg)
      E = resolve(E);
    if (!E)
      return;
    if (E->getKind() == Node::KTemplateArgumentPack) {
      for (Node *C : static_cast<const TemplateArgumentPack *>(E)->getElements())
        expand(C, F);
      return;
    }
    if (E->getKind() == Node::KParameterPackExpansion) {
      const Node *Child = static_cast<const ParameterPackExpansion *>(E)->getChild();
      // The printer of LLVM finds the size of the pack below the expansion while it prints the child.
      OutputBuffer Tmp;
      Child->print(Tmp);
      unsigned N = Tmp.CurrentPackMax;
      std::free(Tmp.getBuffer());
      if (N == NoPack) {
        F(E);
        return;
      }
      unsigned SaveIdx = PackIdx, SaveMax = PackMax;
      PackMax = N;
      for (unsigned I = 0; I < N && !Failed; ++I) {
        PackIdx = I;
        F(Child);
      }
      PackIdx = SaveIdx;
      PackMax = SaveMax;
      return;
    }
    F(E);
  }

  void textType(sd::TypeKind Kind, int Quals, const Node *N) {
    B.tuple(3);
    B.integer(int(Kind));
    B.integer(Quals);
    str(text(N));
  }

  // Emits a tuple of types. `Variadic` is set when the list ends with an ellipsis, which we do not emit.
  void typeList(NodeArray A, bool *Variadic = nullptr) {
    size_t At = B.open();
    uint32_t Count = 0;
    for (Node *E : A)
      expand(E, [&](const Node *N) {
        const Node *R = resolve(N);
        if (Variadic && R && R->getKind() == Node::KNameType &&
            static_cast<const NameType *>(R)->getName() == "...") {
          *Variadic = true;
          return;
        }
        type(N);
        ++Count;
      });
    B.close(At, Count);
  }

  void integerLiteral(const Node *N) {
    std::string_view Value = static_cast<const IntegerLiteral *>(N)->value();
    B.tuple(4);
    B.integer(int(sd::TypeKind::INTEGER));
    B.integer(0);
    str(text(N));
    bool Negative = !Value.empty() && Value[0] == 'n';
    std::string_view Digits = Negative ? Value.substr(1) : Value;
    int64_t V = 0;
    bool AllDigits = !Digits.empty();
    for (char C : Digits)
      AllDigits = AllDigits && isdigit(static_cast<unsigned char>(C));
    if (decimal(Digits, V)) {
      B.integer(Negative ? -V : V);
    } else if (AllDigits) {
      std::string S(Negative ? "-" : "");
      S += Digits;
      B.bigInteger(S);
    } else {
      B.none();
    }
  }

  void templateArg(const Node *N, uint32_t &Count) {
    const Node *R = resolve(N);
    if (!R)
      return;
    ++Count;
    switch (R->getKind()) {
    case Node::KIntegerLiteral:
      integerLiteral(R);
      return;
    case Node::KNameType:
    case Node::KQualType:
    case Node::KPointerType:
    case Node::KReferenceType:
    case Node::KPointerToMemberType:
    case Node::KArrayType:
    case Node::KFunctionType:
    case Node::KNestedName:
    case Node::KNameWithTemplateArgs:
    case Node::KLocalName:
    case Node::KSpecialSubstitution:
    case Node::KExpandedSpecialSubstitution:
    case Node::KAbiTagAttr:
    case Node::KModuleEntity:
    case Node::KGlobalQualifiedName:
    case Node::KQualifiedName:
    case Node::KClosureTypeName:
    case Node::KUnnamedTypeName:
    case Node::KElaboratedTypeSpefType:
    case Node::KVendorExtQualType:
    case Node::KPostfixQualifiedType:
    case Node::KTransformedType:
    case Node::KVectorType:
    case Node::KPixelVectorType:
    case Node::KBinaryFPType:
    case Node::KBitIntType:
      type(R);
      return;
    default:
      textType(sd::TypeKind::OTHER, 0, R);
      return;
    }
  }

  void templateArgs(const Node *TA) {
    NodeArray Params = const_cast<TemplateArgs *>(static_cast<const TemplateArgs *>(TA))->getParams();
    size_t At = B.open();
    uint32_t Count = 0;
    for (Node *E : Params)
      expand(E, [&](const Node *N) { templateArg(N, Count); });
    B.close(At, Count);
  }

  void simpleComponent(sd::ComponentKind Kind, std::string_view Text) {
    B.tuple(6);
    B.integer(int(Kind));
    str(Text);
    B.none();
    B.none();
    B.none();
    B.tuple(0);
  }

  // Emits the last component of a name, without its scope.
  void leaf(const Node *N, const Node *TA, const std::string_view *Tags, size_t NumTags, NameInfo &Info) {
    ++Info.Count;
    Info.InLambda = Info.LastIsLambda;
    Info.LastIsLambda = Info.LastIsCallOperator = false;
    if (TA && TA->getKind() != Node::KTemplateArgs)
      TA = nullptr;

    sd::ComponentKind Kind = sd::ComponentKind::OTHER;
    // The name without ABI tags and template arguments, when it differs from what the node prints.
    std::string_view Base;
    const Node *Target = nullptr;
    NodeArray LambdaParams;
    int Variant = -1;
    bool StdSubstitution = false;

    switch (N->getKind()) {
    case Node::KNameType: {
      std::string_view S = static_cast<const NameType *>(N)->getName();
      Kind = S == "(anonymous namespace)" ? sd::ComponentKind::ANONYMOUS_NAMESPACE
                                          : isOperatorName(S) ? sd::ComponentKind::OPERATOR
                                                              : sd::ComponentKind::IDENTIFIER;
      Info.LastIsCallOperator = S == "operator()";
      break;
    }
    case Node::KCtorDtorName: {
      bool IsDtor = false;
      static_cast<const CtorDtorName *>(N)->match([&](const Node *, bool D, int V) {
        IsDtor = D;
        Variant = V;
      });
      Kind = !IsDtor ? sd::ComponentKind::CONSTRUCTOR
                     : Variant == 0 ? sd::ComponentKind::DELETING_DESTRUCTOR : sd::ComponentKind::DESTRUCTOR;
      break;
    }
    case Node::KConversionOperatorType:
      static_cast<const ConversionOperatorType *>(N)->match([&](const Node *T) { Target = T; });
      Kind = sd::ComponentKind::CONVERSION_OPERATOR;
      break;
    case Node::KLiteralOperator:
      Kind = sd::ComponentKind::LITERAL_OPERATOR;
      break;
    case Node::KClosureTypeName:
      static_cast<const ClosureTypeName *>(N)->match(
          [&](NodeArray, const Node *, NodeArray P, const Node *, std::string_view) { LambdaParams = P; });
      Kind = sd::ComponentKind::LAMBDA;
      Info.LastIsLambda = true;
      break;
    case Node::KUnnamedTypeName:
      Kind = sd::ComponentKind::UNNAMED_TYPE;
      break;
    case Node::KSpecialSubstitution:
    case Node::KExpandedSpecialSubstitution:
      Kind = sd::ComponentKind::STD_SUBSTITUTION;
      Base = N->getBaseName();
      StdSubstitution = true;
      break;
    default:
      break;
    }
    Info.Last = Kind;

    B.tuple(6);
    B.integer(int(Kind));
    Scratch.setCurrentPosition(0);
    print(N);
    size_t BaseSize = Scratch.getCurrentPosition();
    for (size_t I = 0; I < NumTags; ++I) {
      Scratch += "[abi:";
      Scratch += Tags[NumTags - 1 - I];
      Scratch += "]";
    }
    if (TA)
      print(TA);
    std::string_view Text = Scratch;
    // The printed form of a substitution carries the "std::" scope, which is its own component here.
    size_t Skip = StdSubstitution && startsWith(Text, "std::") ? 5 : 0;
    Text = Text.substr(Skip);
    if (Base.empty())
      Base = Text.substr(0, BaseSize - Skip);
    str(Text);
    if (Base == Text)
      B.none();
    else
      str(Base);
    if (TA)
      templateArgs(TA);
    else
      B.none();
    if (Target) {
      type(Target);
    } else if (Kind == sd::ComponentKind::LAMBDA) {
      typeList(LambdaParams);
    } else if (Variant >= 0) {
      B.integer(Variant);
    } else {
      B.none();
    }
    B.tuple(uint32_t(NumTags));
    for (size_t I = 0; I < NumTags; ++I)
      str(Tags[NumTags - 1 - I]);
  }

  // Emits the components of a name and adds their number to `Info.Count`.
  void components(const Node *N, const Node *TA, NameInfo &Info) {
    std::string_view Tags[8];
    size_t NumTags = 0;
    DepthGuard G(*this);
    if (Failed)
      return;
    for (;;) {
      switch (N->getKind()) {
      case Node::KAbiTagAttr: {
        auto *A = static_cast<const AbiTagAttr *>(N);
        if (NumTags < 8)
          Tags[NumTags++] = A->Tag;
        N = A->Base;
        continue;
      }
      case Node::KNameWithTemplateArgs: {
        auto *W = static_cast<const NameWithTemplateArgs *>(N);
        TA = W->TemplateArgs;
        N = W->Name;
        continue;
      }
      case Node::KModuleEntity:
        N = static_cast<const ModuleEntity *>(N)->Name;
        continue;
      case Node::KGlobalQualifiedName:
        static_cast<const GlobalQualifiedName *>(N)->match([&](Node *C) { N = C; });
        continue;
      case Node::KForwardTemplateReference:
      case Node::KParameterPack:
      case Node::KTemplateParamQualifiedArg: {
        const Node *R = resolve(N);
        if (R == N || !R)
          break;
        N = R;
        continue;
      }
      default:
        break;
      }
      break;
    }
    switch (N->getKind()) {
    case Node::KNestedName: {
      auto *NN = static_cast<const NestedName *>(N);
      components(NN->Qual, nullptr, Info);
      leafOrNested(NN->Name, TA, Tags, NumTags, Info);
      return;
    }
    case Node::KMemberLikeFriendName: {
      auto *NN = static_cast<const MemberLikeFriendName *>(N);
      components(NN->Qual, nullptr, Info);
      leafOrNested(NN->Name, TA, Tags, NumTags, Info);
      return;
    }
    case Node::KQualifiedName: {
      const Node *Qual = nullptr, *Name = nullptr;
      static_cast<const QualifiedName *>(N)->match([&](const Node *Q, const Node *M) {
        Qual = Q;
        Name = M;
      });
      components(Qual, nullptr, Info);
      leafOrNested(Name, TA, Tags, NumTags, Info);
      return;
    }
    case Node::KLocalName: {
      auto *L = static_cast<const LocalName *>(N);
      simpleComponent(sd::ComponentKind::LOCAL_SCOPE, text(L->Encoding));
      ++Info.Count;
      components(L->Entity, TA, Info);
      return;
    }
    case Node::KSpecialSubstitution:
    case Node::KExpandedSpecialSubstitution:
      simpleComponent(sd::ComponentKind::IDENTIFIER, "std");
      ++Info.Count;
      leaf(N, TA, Tags, NumTags, Info);
      return;
    default:
      leaf(N, TA, Tags, NumTags, Info);
      return;
    }
  }

  void leafOrNested(const Node *N, const Node *TA, const std::string_view *Tags, size_t NumTags, NameInfo &Info) {
    switch (N->getKind()) {
    case Node::KAbiTagAttr:
    case Node::KNameWithTemplateArgs:
    case Node::KNestedName:
    case Node::KLocalName:
    case Node::KModuleEntity:
      components(N, TA, Info);
      return;
    default:
      leaf(N, TA, Tags, NumTags, Info);
    }
  }

  // Emits the rendered name and the tuple of its components.
  NameInfo name(const Node *N) {
    NameInfo Info;
    str(text(N));
    size_t At = B.open();
    components(N, nullptr, Info);
    B.close(At, Info.Count);
    return Info;
  }

  static bool isStdScope(const Node *N) {
    for (;;) {
      if (N->getKind() == Node::KNameWithTemplateArgs)
        N = static_cast<const NameWithTemplateArgs *>(N)->Name;
      else if (N->getKind() == Node::KAbiTagAttr)
        N = static_cast<const AbiTagAttr *>(N)->Base;
      else
        break;
    }
    if (N->getKind() != Node::KNestedName)
      return false;
    const Node *Q = static_cast<const NestedName *>(N)->Qual;
    return Q->getKind() == Node::KNameType && static_cast<const NameType *>(Q)->getName() == "std";
  }

  void functionType(int Quals, const Node *Ret, NodeArray Params, unsigned CV, FunctionRefQual RQ, bool Noexcept) {
    B.tuple(9);
    B.integer(int(sd::TypeKind::FUNCTION));
    B.integer(Quals);
    if (Ret)
      type(Ret);
    else
      B.none();
    bool Variadic = false;
    typeList(Params, &Variadic);
    B.integer(int(sd::CallingConvention::NONE));
    B.boolean(Variadic);
    B.integer(qualifiers(CV));
    B.integer(int(RQ == FrefQualLValue ? sd::RefQualifier::LVALUE
                                       : RQ == FrefQualRValue ? sd::RefQualifier::RVALUE : sd::RefQualifier::NONE));
    B.integer(Noexcept ? int(sd::FunctionFlag::NOEXCEPT) : 0);
  }

  void namedType(const Node *N, int Quals, sd::TagKind Tag) {
    B.tuple(5);
    B.integer(int(sd::TypeKind::NAMED));
    B.integer(Quals);
    str(text(N));
    B.integer(int(Tag));
    NameInfo Info;
    size_t At = B.open();
    components(N, nullptr, Info);
    B.close(At, Info.Count);
  }

  void type(const Node *N, unsigned Q = 0) {
    DepthGuard G(*this);
    N = resolve(N);
    if (!N || ++Types > MaxTypes)
      Failed = true;
    if (Failed) {
      B.none();
      return;
    }
    // The qualifiers and the pack index are the only state that changes the result for a node.
    uint64_t Context = (uint64_t(PackIdx) << 8) | (Q & 0xff);
    size_t At;
    if (B.Memo.find(N, Context, At)) {
      B.ref(At);
      return;
    }
    At = B.next();
    typeUncached(N, Q);
    if (!Failed && B.Tokens[At].Kind == sd::Builder::TK_Tuple)
      B.Memo.insert(N, Context, At);
  }

  void typeUncached(const Node *N, unsigned Q) {
    int Quals = qualifiers(Q);
    switch (N->getKind()) {
    case Node::KQualType: {
      auto *QT = static_cast<const QualType *>(N);
      type(QT->getChild(), Q | QT->getQuals());
      return;
    }
    case Node::KNameType: {
      std::string_view S = static_cast<const NameType *>(N)->getName();
      if (isBuiltin(S)) {
        B.tuple(3);
        B.integer(int(sd::TypeKind::BUILTIN));
        B.integer(Quals);
        str(S);
        return;
      }
      B.tuple(5);
      B.integer(int(sd::TypeKind::NAMED));
      B.integer(Quals);
      str(S);
      B.integer(int(sd::TagKind::NONE));
      B.tuple(1);
      simpleComponent(sd::ComponentKind::IDENTIFIER, S);
      return;
    }
    case Node::KPointerType:
      B.tuple(3);
      B.integer(int(sd::TypeKind::POINTER));
      B.integer(Quals);
      type(static_cast<const PointerType *>(N)->getPointee());
      return;
    case Node::KReferenceType: {
      const Node *Pointee = nullptr;
      ReferenceKind RK = ReferenceKind::LValue;
      static_cast<const ReferenceType *>(N)->match([&](const Node *P, ReferenceKind K) {
        Pointee = P;
        RK = K;
      });
      // We collapse references in the same way as ReferenceType::collapse.
      for (int I = 0; I < 64; ++I) {
        const Node *R = resolve(Pointee);
        if (!R || R->getKind() != Node::KReferenceType)
          break;
        static_cast<const ReferenceType *>(R)->match([&](const Node *P, ReferenceKind K) {
          Pointee = P;
          if (K == ReferenceKind::LValue)
            RK = ReferenceKind::LValue;
        });
      }
      B.tuple(3);
      B.integer(int(RK == ReferenceKind::LValue ? sd::TypeKind::LVALUE_REFERENCE : sd::TypeKind::RVALUE_REFERENCE));
      B.integer(Quals);
      type(Pointee);
      return;
    }
    case Node::KPointerToMemberType: {
      const Node *Class = nullptr, *Member = nullptr;
      static_cast<const PointerToMemberType *>(N)->match([&](const Node *C, const Node *M) {
        Class = C;
        Member = M;
      });
      B.tuple(4);
      B.integer(int(sd::TypeKind::MEMBER_POINTER));
      B.integer(Quals);
      type(Member);
      type(Class);
      return;
    }
    case Node::KArrayType: {
      const Node *Element = nullptr, *Dimension = nullptr;
      static_cast<const ArrayType *>(N)->match([&](const Node *E, Node *D) {
        Element = E;
        Dimension = D;
      });
      B.tuple(4);
      B.integer(int(sd::TypeKind::ARRAY));
      B.integer(Quals);
      type(Element);
      // The parser stores a constant bound as a NameType of digits. A template argument gives an IntegerLiteral.
      std::string_view Digits;
      const Node *Bound = Dimension ? resolve(Dimension) : nullptr;
      if (Bound && Bound->getKind() == Node::KNameType)
        Digits = static_cast<const NameType *>(Bound)->getName();
      else if (Bound && Bound->getKind() == Node::KIntegerLiteral)
        Digits = static_cast<const IntegerLiteral *>(Bound)->value();
      int64_t Length = 0;
      if (decimal(Digits, Length))
        B.integer(Length);
      else
        B.none();
      return;
    }
    case Node::KFunctionType: {
      const Node *Ret = nullptr, *ExceptionSpec = nullptr;
      NodeArray Params;
      unsigned CV = 0;
      FunctionRefQual RQ = FrefQualNone;
      static_cast<const FunctionType *>(N)->match(
          [&](const Node *R, NodeArray P, Qualifiers C, FunctionRefQual F, const Node *E) {
            Ret = R;
            Params = P;
            CV = C;
            RQ = F;
            ExceptionSpec = E;
          });
      // A function type keeps a "(void)" parameter list as one void node.
      if (Params.size() == 1 && Params[0]->getKind() == Node::KNameType &&
          static_cast<const NameType *>(Params[0])->getName() == "void")
        Params = NodeArray();
      functionType(Quals, Ret, Params, CV, RQ, ExceptionSpec != nullptr);
      return;
    }
    case Node::KElaboratedTypeSpefType: {
      std::string_view Key;
      const Node *Child = nullptr;
      static_cast<const ElaboratedTypeSpefType *>(N)->match([&](std::string_view K, Node *C) {
        Key = K;
        Child = C;
      });
      namedType(Child, Quals,
                Key == "struct" ? sd::TagKind::STRUCT
                                : Key == "union" ? sd::TagKind::UNION
                                                 : Key == "enum" ? sd::TagKind::ENUM : sd::TagKind::NONE);
      return;
    }
    case Node::KNestedName:
    case Node::KNameWithTemplateArgs:
    case Node::KLocalName:
    case Node::KSpecialSubstitution:
    case Node::KExpandedSpecialSubstitution:
    case Node::KAbiTagAttr:
    case Node::KModuleEntity:
    case Node::KGlobalQualifiedName:
    case Node::KQualifiedName:
    case Node::KClosureTypeName:
    case Node::KUnnamedTypeName:
      namedType(N, Quals, sd::TagKind::NONE);
      return;
    case Node::KBinaryFPType:
    case Node::KBitIntType:
      textType(sd::TypeKind::BUILTIN, Quals, N);
      return;
    default:
      textType(sd::TypeKind::OTHER, Quals, N);
      return;
    }
  }

  // Reads the offsets of a thunk from the mangled name.
  void thunk(std::string_view Mangled) {
    int64_t Offsets[4] = {0, 0, 0, 0};
    bool Present[4] = {false, false, false, false};
    std::string_view S = Mangled;
    while (!S.empty() && S[0] == '_')
      S.remove_prefix(1);
    if (startsWith(S, "ZT")) {
      S.remove_prefix(2);
      bool Covariant = !S.empty() && S[0] == 'c';
      if (Covariant)
        S.remove_prefix(1);
      bool Virtual = false;
      if (callOffset(S, Offsets[0], Offsets[1], Virtual)) {
        Present[0] = true;
        Present[1] = Virtual;
        if (Covariant && callOffset(S, Offsets[2], Offsets[3], Virtual)) {
          Present[2] = true;
          Present[3] = Virtual;
        }
      }
    }
    B.tuple(9);
    for (int I = 0; I < 5; ++I)
      B.none();
    for (int I = 0; I < 4; ++I) {
      if (Present[I])
        B.integer(Offsets[I]);
      else
        B.none();
    }
  }

public:
  explicit Walker(sd::Builder &B_) : B(B_), CharsStart(B_.Chars.size()) { B.Memo.reset(); }
  ~Walker() { std::free(Scratch.getBuffer()); }

  bool symbol(const Node *Root, std::string_view Mangled) {
    B.tuple(12);
    str(text(Root));
    B.integer(int(sd::Scheme::ITANIUM));

    std::string_view Suffix;
    bool HasSuffix = false;
    // The parser can put a synthetic ".alloc_token" suffix around the suffix of the name. We keep the inner one.
    while (Root->getKind() == Node::KDotSuffix) {
      const Node *Prefix = nullptr;
      std::string_view S;
      static_cast<const DotSuffix *>(Root)->match([&](const Node *P, std::string_view X) {
        Prefix = P;
        S = X;
      });
      Suffix = S;
      HasSuffix = true;
      Root = Prefix;
    }

    sd::SymbolKind Kind;
    const Node *Body = Root;
    if (Root->getKind() == Node::KSpecialName) {
      std::string_view Special;
      static_cast<const SpecialName *>(Root)->match([&](std::string_view S, const Node *C) {
        Special = S;
        Body = C;
      });
      Kind = sd::SymbolKind::OTHER;
      for (const SpecialKind &K : SpecialKinds)
        if (Special == K.Prefix)
          Kind = K.Kind;
      // A thunk to a name that is not a function does not occur in practice.
      if (isThunk(Kind) && Body->getKind() != Node::KFunctionEncoding)
        Kind = sd::SymbolKind::OTHER;
    } else if (Root->getKind() == Node::KCtorVtableSpecialName) {
      Kind = sd::SymbolKind::CONSTRUCTION_VTABLE;
      static_cast<const CtorVtableSpecialName *>(Root)->match([&](const Node *First, const Node *) { Body = First; });
    } else if (Root->getKind() == Node::KFunctionEncoding) {
      Kind = sd::SymbolKind::FUNCTION;
    } else if (startsWith(Mangled, "_Z") || startsWith(Mangled, "__Z")) {
      Kind = sd::SymbolKind::DATA;
    } else {
      Kind = sd::SymbolKind::TYPE;
    }
    B.integer(int(Kind));

    bool IsFunction = Kind == sd::SymbolKind::FUNCTION || isThunk(Kind);
    bool IsType = Kind == sd::SymbolKind::TYPE || Kind == sd::SymbolKind::VTABLE || Kind == sd::SymbolKind::VTT ||
                  Kind == sd::SymbolKind::CONSTRUCTION_VTABLE || Kind == sd::SymbolKind::TYPEINFO ||
                  Kind == sd::SymbolKind::TYPEINFO_NAME;
    const FunctionEncoding *E =
        Body->getKind() == Node::KFunctionEncoding ? static_cast<const FunctionEncoding *>(Body) : nullptr;
    sd::MemberKind Member = sd::MemberKind::UNKNOWN;
    NameInfo Info;
    if (IsType) {
      B.none();
      B.tuple(0);
      B.none();
      type(Body);
    } else {
      const Node *Name = E ? E->getName() : Body;
      Info = name(Name);
      if (IsFunction) {
        functionType(0, E->getReturnType(), E->getParams(), E->getCVQuals(), E->getRefQual(), false);
        NodeArray Params = E->getParams();
        bool ExplicitThis = Params.size() && Params[0]->getKind() == Node::KExplicitObjectParameter;
        bool IsStructor = Info.Last == sd::ComponentKind::CONSTRUCTOR || Info.Last == sd::ComponentKind::DESTRUCTOR ||
                          Info.Last == sd::ComponentKind::DELETING_DESTRUCTOR;
        if (isThunk(Kind))
          Member = sd::MemberKind::VIRTUAL;
        else if (IsStructor || Info.Last == sd::ComponentKind::CONVERSION_OPERATOR || E->getCVQuals() != QualNone ||
                 E->getRefQual() != FrefQualNone || (Info.InLambda && Info.LastIsCallOperator))
          Member = sd::MemberKind::INSTANCE;
        else if (ExplicitThis)
          Member = sd::MemberKind::STATIC;
        else if (Info.Count <= 1 || isStdScope(Name))
          Member = sd::MemberKind::NON_MEMBER;
      } else {
        B.none();
        if (Kind == sd::SymbolKind::DATA && Info.Count <= 1)
          Member = sd::MemberKind::NON_MEMBER;
      }
      B.none();
    }
    B.integer(int(Member));
    B.integer(int(sd::Access::NONE));
    B.integer(int(Info.Last));
    if (isThunk(Kind))
      thunk(Mangled);
    else
      B.none();
    B.strOrNone(Suffix, HasSuffix);
    return !Failed;
  }
};

} // namespace

bool sd::demangleItanium(std::string_view Mangled, Builder &B) {
  if (Mangled.size() < 2 || Mangled.size() > MaxItaniumLength || hasLongTemplateParamDeclRun(Mangled))
    return false;
  Parser P(Mangled.data(), Mangled.data() + Mangled.size());
  P.ASTAllocator.InputLength = Mangled.size();
  Node *AST = P.parse();
  if (!AST || !P.ASTAllocator.isPrintable(AST))
    return false;
  Builder::Mark M = B.mark();
  Walker W(B);
  if (!W.symbol(AST, Mangled)) {
    B.rollback(M);
    return false;
  }
  return true;
}
