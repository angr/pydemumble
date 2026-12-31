// Structured view of the AST of LLVM's Microsoft demangler.
//
// The AST of LLVM loses some facts, and this file works around the losses as follows.
// - A back-referenced name is memorized as rendered text. We find its template arguments by looking for an
//   earlier template name with the same rendered text.
// - `demangleFunctionEncoding` overwrites the node kind of a ThunkSignatureNode. We use the FunctionClass flags
//   to tell thunks apart.
// - A local scope is one identifier that holds the rendered text of the enclosing symbol.

#include "structured.h"
#include "tags.h"

#include "llvm/Demangle/MicrosoftDemangle.h"
#include "llvm/Demangle/MicrosoftDemangleNodes.h"
#include "llvm/Demangle/Utility.h"

#include <cstdlib>
#include <functional>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace sd = pydemumble::structured;
using namespace llvm::ms_demangle;

namespace {

// The maximum nesting of types and names that we walk.
constexpr unsigned MaxDepth = 256;
// The maximum number of bytes of text that we render for one name.
constexpr size_t MaxChars = 4u << 20;

bool startsWith(std::string_view S, std::string_view Prefix) { return S.substr(0, Prefix.size()) == Prefix; }

int qualifiers(uint8_t Q) {
  int R = 0;
  if (Q & Q_Const)
    R |= int(sd::Qualifier::CONST);
  if (Q & Q_Volatile)
    R |= int(sd::Qualifier::VOLATILE);
  if (Q & Q_Restrict)
    R |= int(sd::Qualifier::RESTRICT);
  if (Q & Q_Unaligned)
    R |= int(sd::Qualifier::UNALIGNED);
  return R;
}

const char *primitiveName(PrimitiveKind K) {
  switch (K) {
  case PrimitiveKind::Void:
    return "void";
  case PrimitiveKind::Bool:
    return "bool";
  case PrimitiveKind::Char:
    return "char";
  case PrimitiveKind::Schar:
    return "signed char";
  case PrimitiveKind::Uchar:
    return "unsigned char";
  case PrimitiveKind::Char8:
    return "char8_t";
  case PrimitiveKind::Char16:
    return "char16_t";
  case PrimitiveKind::Char32:
    return "char32_t";
  case PrimitiveKind::Short:
    return "short";
  case PrimitiveKind::Ushort:
    return "unsigned short";
  case PrimitiveKind::Int:
    return "int";
  case PrimitiveKind::Uint:
    return "unsigned int";
  case PrimitiveKind::Long:
    return "long";
  case PrimitiveKind::Ulong:
    return "unsigned long";
  case PrimitiveKind::Int64:
    return "__int64";
  case PrimitiveKind::Uint64:
    return "unsigned __int64";
  case PrimitiveKind::Wchar:
    return "wchar_t";
  case PrimitiveKind::Float:
    return "float";
  case PrimitiveKind::Double:
    return "double";
  case PrimitiveKind::Ldouble:
    return "long double";
  case PrimitiveKind::Nullptr:
    return "std::nullptr_t";
  case PrimitiveKind::Auto:
    return "auto";
  case PrimitiveKind::DecltypeAuto:
    return "decltype(auto)";
  }
  return "?";
}

sd::CallingConvention callingConvention(CallingConv C) {
  switch (C) {
  case CallingConv::None:
    return sd::CallingConvention::NONE;
  case CallingConv::Cdecl:
    return sd::CallingConvention::CDECL;
  case CallingConv::Pascal:
    return sd::CallingConvention::PASCAL;
  case CallingConv::Thiscall:
    return sd::CallingConvention::THISCALL;
  case CallingConv::Stdcall:
    return sd::CallingConvention::STDCALL;
  case CallingConv::Fastcall:
    return sd::CallingConvention::FASTCALL;
  case CallingConv::Clrcall:
    return sd::CallingConvention::CLRCALL;
  case CallingConv::Eabi:
    return sd::CallingConvention::EABI;
  case CallingConv::Vectorcall:
    return sd::CallingConvention::VECTORCALL;
  case CallingConv::Regcall:
    return sd::CallingConvention::REGCALL;
  case CallingConv::Swift:
    return sd::CallingConvention::SWIFT;
  case CallingConv::SwiftAsync:
    return sd::CallingConvention::SWIFT_ASYNC;
  }
  return sd::CallingConvention::NONE;
}

sd::ComponentKind intrinsicKind(IntrinsicFunctionKind K) {
  switch (K) {
  case IntrinsicFunctionKind::ScalarDelDtor:
    return sd::ComponentKind::SCALAR_DELETING_DESTRUCTOR;
  case IntrinsicFunctionKind::VecDelDtor:
    return sd::ComponentKind::VECTOR_DELETING_DESTRUCTOR;
  case IntrinsicFunctionKind::VbaseDtor:
    return sd::ComponentKind::VBASE_DESTRUCTOR;
  case IntrinsicFunctionKind::DefaultCtorClosure:
  case IntrinsicFunctionKind::CopyCtorClosure:
  case IntrinsicFunctionKind::LocalVftableCtorClosure:
    return sd::ComponentKind::CONSTRUCTOR_CLOSURE;
  case IntrinsicFunctionKind::VecCtorIter:
  case IntrinsicFunctionKind::VecDtorIter:
  case IntrinsicFunctionKind::VecVbaseCtorIter:
  case IntrinsicFunctionKind::EHVecCtorIter:
  case IntrinsicFunctionKind::EHVecDtorIter:
  case IntrinsicFunctionKind::EHVecVbaseCtorIter:
  case IntrinsicFunctionKind::ManVectorCtorIter:
  case IntrinsicFunctionKind::ManVectorDtorIter:
  case IntrinsicFunctionKind::EHVectorCopyCtorIter:
  case IntrinsicFunctionKind::EHVectorVbaseCopyCtorIter:
  case IntrinsicFunctionKind::VectorCopyCtorIter:
  case IntrinsicFunctionKind::VectorVbaseCopyCtorIter:
  case IntrinsicFunctionKind::ManVectorVbaseCopyCtorIter:
    return sd::ComponentKind::VECTOR_ITERATOR;
  case IntrinsicFunctionKind::VdispMap:
    return sd::ComponentKind::SPECIAL;
  default:
    return sd::ComponentKind::OPERATOR;
  }
}

sd::ComponentKind namedKind(std::string_view S) {
  if (startsWith(S, "`anonymous namespace"))
    return sd::ComponentKind::ANONYMOUS_NAMESPACE;
  if (!S.empty() && S[0] == '`')
    return S.find("'::`") != S.npos ? sd::ComponentKind::LOCAL_SCOPE : sd::ComponentKind::SPECIAL;
  if (startsWith(S, "<lambda_"))
    return sd::ComponentKind::LAMBDA;
  if (startsWith(S, "<unnamed-"))
    return sd::ComponentKind::UNNAMED_TYPE;
  return sd::ComponentKind::IDENTIFIER;
}

class Walker {
  sd::Builder &B;
  OutputBuffer Scratch;
  size_t Rendered = 0;
  unsigned Depth = 0;
  bool Failed = false;
  // The number of back-referenced template names whose template arguments we could not find.
  unsigned Unresolved = 0;

  struct TemplateName {
    size_t Offset;
    size_t Size;
    const NamedIdentifierNode *Node;
  };
  // The template names that we have walked so far, with the positions of their rendered text in `B.Chars`.
  std::vector<TemplateName> Seen;

  struct NamedType {
    size_t Hash;
    size_t Token;
  };
  // The named types that we have emitted so far.
  std::vector<NamedType> Named;

  struct DepthGuard {
    Walker &W;
    explicit DepthGuard(Walker &W_) : W(W_) {
      if (++W.Depth > MaxDepth)
        W.Failed = true;
    }
    ~DepthGuard() { --W.Depth; }
  };

  // The result is only valid until the next call.
  std::string_view text(const Node *N) {
    Scratch.setCurrentPosition(0);
    if (Failed)
      return std::string_view();
    N->output(Scratch, OF_Default);
    Rendered += Scratch.getCurrentPosition();
    if (Rendered > MaxChars)
      Failed = true;
    return Scratch;
  }

  void unsignedInteger(uint64_t V) {
    if (V <= uint64_t(std::numeric_limits<int64_t>::max()))
      B.integer(int64_t(V));
    else
      B.bigInteger(std::to_string(V));
  }

  const NamedIdentifierNode *findTemplateName(std::string_view S) const {
    for (const TemplateName &T : Seen)
      if (std::string_view(B.Chars.data() + T.Offset, T.Size) == S)
        return T.Node;
    return nullptr;
  }

  void templateArgs(const NodeArrayNode *Params) {
    size_t At;
    if (B.Memo.find(Params, 0, At)) {
      B.ref(At);
      return;
    }
    At = B.next();
    unsigned Before = Unresolved;
    templateArgsUncached(Params);
    if (Unresolved == Before && !Failed)
      B.Memo.insert(Params, 0, At);
  }

  void templateArgsUncached(const NodeArrayNode *Params) {
    B.tuple(uint32_t(Params->Count));
    for (size_t I = 0; I < Params->Count; ++I) {
      const Node *N = Params->Nodes[I];
      if (N->kind() >= NodeKind::TypeStart && N->kind() <= NodeKind::TypeEnd) {
        type(static_cast<const TypeNode *>(N));
      } else if (N->kind() == NodeKind::IntegerLiteral) {
        auto *IL = static_cast<const IntegerLiteralNode *>(N);
        B.tuple(4);
        B.integer(int(sd::TypeKind::INTEGER));
        B.integer(0);
        B.str(text(N));
        if (!IL->IsNegative)
          unsignedInteger(IL->Value);
        else if (IL->Value <= uint64_t(std::numeric_limits<int64_t>::max()))
          B.integer(-int64_t(IL->Value));
        else
          B.bigInteger("-" + std::to_string(IL->Value));
      } else {
        B.tuple(3);
        B.integer(int(sd::TypeKind::OTHER));
        B.integer(0);
        B.str(text(N));
      }
    }
  }

  sd::ComponentKind component(const IdentifierNode *I) {
    DepthGuard G(*this);
    sd::ComponentKind Kind = sd::ComponentKind::OTHER;
    const NodeArrayNode *Params = I->TemplateParams;
    // The name without the template arguments, when the node has it.
    std::string_view Base;
    const TypeNode *Target = nullptr;

    switch (I->kind()) {
    case NodeKind::NamedIdentifier: {
      auto *N = static_cast<const NamedIdentifierNode *>(I);
      std::string_view S = N->Name;
      Kind = namedKind(S);
      Base = S;
      if (!Params && Kind == sd::ComponentKind::IDENTIFIER && S.find('<') != S.npos) {
        if (const NamedIdentifierNode *Original = findTemplateName(S)) {
          Base = Original->Name;
          Params = Original->TemplateParams;
        } else {
          ++Unresolved;
        }
      }
      break;
    }
    case NodeKind::StructorIdentifier:
      Kind = static_cast<const StructorIdentifierNode *>(I)->IsDestructor ? sd::ComponentKind::DESTRUCTOR
                                                                           : sd::ComponentKind::CONSTRUCTOR;
      break;
    case NodeKind::IntrinsicFunctionIdentifier:
      Kind = intrinsicKind(static_cast<const IntrinsicFunctionIdentifierNode *>(I)->Operator);
      break;
    case NodeKind::ConversionOperatorIdentifier:
      Kind = sd::ComponentKind::CONVERSION_OPERATOR;
      Base = "operator";
      Target = static_cast<const ConversionOperatorIdentifierNode *>(I)->TargetType;
      break;
    case NodeKind::LiteralOperatorIdentifier:
      Kind = sd::ComponentKind::LITERAL_OPERATOR;
      break;
    case NodeKind::VcallThunkIdentifier:
      Kind = sd::ComponentKind::VCALL_THUNK;
      break;
    case NodeKind::DynamicStructorIdentifier:
      Kind = static_cast<const DynamicStructorIdentifierNode *>(I)->IsDestructor
                 ? sd::ComponentKind::DYNAMIC_ATEXIT_DESTRUCTOR
                 : sd::ComponentKind::DYNAMIC_INITIALIZER;
      break;
    case NodeKind::LocalStaticGuardIdentifier:
    case NodeKind::RttiBaseClassDescriptor:
      Kind = sd::ComponentKind::SPECIAL;
      break;
    default:
      break;
    }

    B.tuple(6);
    B.integer(int(Kind));
    size_t TextAt = B.Chars.size();
    std::string_view Text = text(I);
    size_t TextSize = Text.size();
    B.str(Text);
    if (I->TemplateParams && I->kind() == NodeKind::NamedIdentifier)
      Seen.push_back({TextAt, TextSize, static_cast<const NamedIdentifierNode *>(I)});
    if (!Params) {
      B.none();
      B.none();
    } else {
      if (Base.empty()) {
        // The node prints its template arguments last, inside angle brackets.
        size_t Suffix = text(Params).size() + 2;
        Base = std::string_view(B.Chars.data() + TextAt, TextSize);
        Base = Base.substr(0, Base.size() >= Suffix ? Base.size() - Suffix : 0);
        // `Base` points into `B.Chars`, which the next string may reallocate.
        std::string Copy(Base);
        B.str(Copy);
      } else {
        B.str(Base);
      }
      templateArgs(Params);
    }
    if (Target)
      type(Target);
    else
      B.none();
    B.tuple(0);
    return Kind;
  }

  // Returns the kind of the last component.
  sd::ComponentKind components(const QualifiedNameNode *Q) {
    sd::ComponentKind Last = sd::ComponentKind::NONE;
    B.tuple(uint32_t(Q->Components->Count));
    for (size_t I = 0; I < Q->Components->Count; ++I)
      Last = component(static_cast<const IdentifierNode *>(Q->Components->Nodes[I]));
    return Last;
  }

  void namedType(const QualifiedNameNode *Q, int Quals, sd::TagKind Tag) {
    std::string_view Text = text(Q);
    size_t Hash = std::hash<std::string_view>()(Text) * 31 + size_t(Quals) * 8 + size_t(Tag);
    // A named type prints its whole structure, so two named types with the same text have the same tuple.
    for (const NamedType &N : Named) {
      if (N.Hash == Hash && B.Tokens[N.Token + 2].V == Quals && B.view(B.Tokens[N.Token + 3]) == Text &&
          B.Tokens[N.Token + 4].V == int(Tag)) {
        B.ref(N.Token);
        return;
      }
    }
    size_t At = B.next();
    unsigned Before = Unresolved;
    B.tuple(5);
    B.integer(int(sd::TypeKind::NAMED));
    B.integer(Quals);
    B.str(Text);
    B.integer(int(Tag));
    components(Q);
    if (Unresolved == Before && !Failed)
      Named.push_back({Hash, At});
  }

  void functionType(const FunctionSignatureNode *S, bool TopLevel) {
    uint16_t FC = S->FunctionClass;
    int Flags = 0;
    if (S->IsNoexcept)
      Flags |= int(sd::FunctionFlag::NOEXCEPT);
    if (TopLevel && (FC & FC_ExternC))
      Flags |= int(sd::FunctionFlag::EXTERN_C);
    if (TopLevel && (FC & FC_NoParameterList))
      Flags |= int(sd::FunctionFlag::NO_PARAMETER_LIST);

    B.tuple(9);
    B.integer(int(sd::TypeKind::FUNCTION));
    B.integer(0);
    if (S->ReturnType)
      type(S->ReturnType);
    else
      B.none();
    if (S->Params) {
      B.tuple(uint32_t(S->Params->Count));
      for (size_t I = 0; I < S->Params->Count; ++I)
        type(static_cast<const TypeNode *>(S->Params->Nodes[I]));
    } else {
      B.tuple(0);
    }
    B.integer(int(callingConvention(S->CallConvention)));
    B.boolean(S->IsVariadic);
    B.integer(qualifiers(S->Quals));
    B.integer(int(S->RefQualifier == FunctionRefQualifier::Reference
                      ? sd::RefQualifier::LVALUE
                      : S->RefQualifier == FunctionRefQualifier::RValueReference ? sd::RefQualifier::RVALUE
                                                                                 : sd::RefQualifier::NONE));
    B.integer(Flags);
  }

  void arrayType(const ArrayTypeNode *A, size_t Dim) {
    size_t Count = A->Dimensions ? A->Dimensions->Count : 0;
    B.tuple(4);
    B.integer(int(sd::TypeKind::ARRAY));
    B.integer(Dim == 0 ? qualifiers(A->Quals) : 0);
    if (Dim + 1 < Count)
      arrayType(A, Dim + 1);
    else
      type(A->ElementType);
    if (Dim < Count && A->Dimensions->Nodes[Dim]->kind() == NodeKind::IntegerLiteral)
      unsignedInteger(static_cast<const IntegerLiteralNode *>(A->Dimensions->Nodes[Dim])->Value);
    else
      B.none();
  }

  void type(const TypeNode *T) {
    DepthGuard G(*this);
    if (Failed || !T) {
      Failed = true;
      B.none();
      return;
    }
    size_t At;
    if (B.Memo.find(T, 0, At)) {
      B.ref(At);
      return;
    }
    At = B.next();
    unsigned Before = Unresolved;
    typeUncached(T);
    // A later walk of this type can resolve the back-references that this walk could not resolve.
    if (Unresolved == Before && !Failed)
      B.Memo.insert(T, 0, At);
  }

  void typeUncached(const TypeNode *T) {
    int Quals = qualifiers(T->Quals);
    switch (T->kind()) {
    case NodeKind::PrimitiveType:
      B.tuple(3);
      B.integer(int(sd::TypeKind::BUILTIN));
      B.integer(Quals);
      B.str(primitiveName(static_cast<const PrimitiveTypeNode *>(T)->PrimKind));
      return;
    case NodeKind::PointerType: {
      auto *P = static_cast<const PointerTypeNode *>(T);
      if (P->ClassParent) {
        B.tuple(4);
        B.integer(int(sd::TypeKind::MEMBER_POINTER));
        B.integer(Quals);
        type(P->Pointee);
        namedType(P->ClassParent, 0, sd::TagKind::NONE);
        return;
      }
      B.tuple(3);
      B.integer(int(P->Affinity == PointerAffinity::Reference
                        ? sd::TypeKind::LVALUE_REFERENCE
                        : P->Affinity == PointerAffinity::RValueReference ? sd::TypeKind::RVALUE_REFERENCE
                                                                          : sd::TypeKind::POINTER));
      B.integer(Quals);
      type(P->Pointee);
      return;
    }
    case NodeKind::TagType: {
      auto *G2 = static_cast<const TagTypeNode *>(T);
      namedType(G2->QualifiedName, Quals,
                G2->Tag == TagKind::Class
                    ? sd::TagKind::CLASS
                    : G2->Tag == TagKind::Struct ? sd::TagKind::STRUCT
                                                 : G2->Tag == TagKind::Union ? sd::TagKind::UNION : sd::TagKind::ENUM);
      return;
    }
    case NodeKind::ArrayType:
      arrayType(static_cast<const ArrayTypeNode *>(T), 0);
      return;
    case NodeKind::FunctionSignature:
    case NodeKind::ThunkSignature:
      functionType(static_cast<const FunctionSignatureNode *>(T), false);
      return;
    case NodeKind::Custom: {
      auto *C = static_cast<const CustomTypeNode *>(T);
      B.tuple(5);
      B.integer(int(sd::TypeKind::NAMED));
      B.integer(Quals);
      B.str(text(T));
      B.integer(int(sd::TagKind::NONE));
      B.tuple(1);
      component(C->Identifier);
      return;
    }
    default:
      B.tuple(3);
      B.integer(int(sd::TypeKind::OTHER));
      B.integer(Quals);
      B.str(text(T));
      return;
    }
  }

  static std::string_view lastName(const SymbolNode *S) {
    if (!S->Name || !S->Name->Components || S->Name->Components->Count == 0)
      return {};
    const Node *Last = S->Name->Components->Nodes[S->Name->Components->Count - 1];
    if (Last->kind() != NodeKind::NamedIdentifier)
      return {};
    return static_cast<const NamedIdentifierNode *>(Last)->Name;
  }

  static bool isVcallThunk(const SymbolNode *S) {
    if (!S->Name || !S->Name->Components || S->Name->Components->Count == 0)
      return false;
    return S->Name->Components->Nodes[S->Name->Components->Count - 1]->kind() == NodeKind::VcallThunkIdentifier;
  }

  static sd::SymbolKind symbolKind(const SymbolNode *S) {
    std::string_view Last = lastName(S);
    switch (S->kind()) {
    case NodeKind::FunctionSymbol: {
      uint16_t FC = static_cast<const FunctionSymbolNode *>(S)->Signature->FunctionClass;
      if (isVcallThunk(S))
        return sd::SymbolKind::VCALL_THUNK;
      if (FC & FC_StaticThisAdjust)
        return sd::SymbolKind::ADJUSTOR_THUNK;
      if (FC & FC_VirtualThisAdjustEx)
        return sd::SymbolKind::VTORDISPEX_THUNK;
      if (FC & FC_VirtualThisAdjust)
        return sd::SymbolKind::VTORDISP_THUNK;
      return sd::SymbolKind::FUNCTION;
    }
    case NodeKind::VariableSymbol:
      if (Last == "`RTTI Type Descriptor'")
        return sd::SymbolKind::TYPEINFO;
      if (Last == "`RTTI Type Descriptor Name'")
        return sd::SymbolKind::TYPEINFO_NAME;
      if (startsWith(Last, "`RTTI ") || (S->Name && S->Name->Components && S->Name->Components->Count &&
                                         S->Name->Components->Nodes[S->Name->Components->Count - 1]->kind() ==
                                             NodeKind::RttiBaseClassDescriptor))
        return sd::SymbolKind::RTTI;
      return sd::SymbolKind::DATA;
    case NodeKind::SpecialTableSymbol:
      if (Last == "`vftable'" || Last == "`local vftable'")
        return sd::SymbolKind::VTABLE;
      if (Last == "`vbtable'")
        return sd::SymbolKind::VBTABLE;
      return sd::SymbolKind::RTTI;
    case NodeKind::LocalStaticGuardVariable:
      return sd::SymbolKind::GUARD_VARIABLE;
    case NodeKind::EncodedStringLiteral:
      return sd::SymbolKind::STRING_LITERAL;
    default:
      return sd::SymbolKind::OTHER;
    }
  }

  void thunk(const FunctionSymbolNode *F, sd::SymbolKind Kind) {
    if (Kind == sd::SymbolKind::FUNCTION) {
      B.none();
      return;
    }
    B.tuple(9);
    if (Kind == sd::SymbolKind::VCALL_THUNK) {
      auto *V = static_cast<const VcallThunkIdentifierNode *>(
          F->Name->Components->Nodes[F->Name->Components->Count - 1]);
      for (int I = 0; I < 4; ++I)
        B.none();
      unsignedInteger(V->OffsetInVTable);
    } else {
      // The flags of the function class tell us that the signature is a ThunkSignatureNode.
      auto *T = static_cast<const ThunkSignatureNode *>(F->Signature);
      B.integer(T->ThisAdjust.StaticOffset);
      if (Kind == sd::SymbolKind::ADJUSTOR_THUNK)
        B.none();
      else
        B.integer(T->ThisAdjust.VtordispOffset);
      if (Kind == sd::SymbolKind::VTORDISPEX_THUNK) {
        B.integer(T->ThisAdjust.VBPtrOffset);
        B.integer(T->ThisAdjust.VBOffsetOffset);
      } else {
        B.none();
        B.none();
      }
      B.none();
    }
    for (int I = 0; I < 4; ++I)
      B.none();
  }

public:
  explicit Walker(sd::Builder &B_) : B(B_) { B.Memo.reset(); }
  ~Walker() { std::free(Scratch.getBuffer()); }

  bool symbol(const SymbolNode *S) {
    sd::SymbolKind Kind = symbolKind(S);
    sd::MemberKind Member = sd::MemberKind::UNKNOWN;
    sd::Access Access = sd::Access::NONE;
    const FunctionSymbolNode *F = nullptr;
    const TypeNode *DataType = nullptr;

    if (S->kind() == NodeKind::FunctionSymbol) {
      F = static_cast<const FunctionSymbolNode *>(S);
      uint16_t FC = F->Signature->FunctionClass;
      if (FC & FC_Public)
        Access = sd::Access::PUBLIC;
      else if (FC & FC_Protected)
        Access = sd::Access::PROTECTED;
      else if (FC & FC_Private)
        Access = sd::Access::PRIVATE;
      if (FC & FC_Global)
        Member = sd::MemberKind::NON_MEMBER;
      else if (FC & FC_Static)
        Member = sd::MemberKind::STATIC;
      else if (FC & FC_Virtual)
        Member = sd::MemberKind::VIRTUAL;
      else if ((FC & FC_NoParameterList) && Kind != sd::SymbolKind::VCALL_THUNK)
        Member = sd::MemberKind::NON_MEMBER;
      else
        Member = sd::MemberKind::INSTANCE;
    } else if (S->kind() == NodeKind::VariableSymbol) {
      auto *V = static_cast<const VariableSymbolNode *>(S);
      DataType = V->Type;
      switch (V->SC) {
      case StorageClass::PrivateStatic:
        Access = sd::Access::PRIVATE;
        Member = sd::MemberKind::STATIC;
        break;
      case StorageClass::ProtectedStatic:
        Access = sd::Access::PROTECTED;
        Member = sd::MemberKind::STATIC;
        break;
      case StorageClass::PublicStatic:
        Access = sd::Access::PUBLIC;
        Member = sd::MemberKind::STATIC;
        break;
      case StorageClass::Global:
      case StorageClass::FunctionLocalStatic:
        Member = sd::MemberKind::NON_MEMBER;
        break;
      default:
        break;
      }
    }

    B.tuple(12);
    B.str(text(S));
    B.integer(int(sd::Scheme::MICROSOFT));
    B.integer(int(Kind));
    sd::ComponentKind NameKind = sd::ComponentKind::NONE;
    if (S->Name && S->Name->Components) {
      B.str(text(S->Name));
      NameKind = components(S->Name);
    } else {
      B.none();
      B.tuple(0);
    }
    if (F)
      functionType(F->Signature, true);
    else
      B.none();
    if (DataType)
      type(DataType);
    else
      B.none();
    B.integer(int(Member));
    B.integer(int(Access));
    B.integer(int(NameKind));
    if (F)
      thunk(F, Kind);
    else
      B.none();
    B.none();
    return !Failed;
  }
};

} // namespace

bool sd::demangleMicrosoft(std::string_view Mangled, Builder &B) {
  if (Mangled.size() > MaxMicrosoftLength)
    return false;
  Demangler D;
  std::string_view Name = Mangled;
  SymbolNode *AST = D.parse(Name);
  if (D.Error || !AST)
    return false;
  Builder::Mark M = B.mark();
  Walker W(B);
  if (!W.symbol(AST)) {
    B.rollback(M);
    return false;
  }
  return true;
}
