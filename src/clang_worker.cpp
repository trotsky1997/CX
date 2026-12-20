// One process per Clang replay. Never load compiler-specific objects into the CX host.
#include <clang/AST/ASTConsumer.h>
#include <clang/AST/ASTContext.h>
#include <clang/AST/DeclCXX.h>
#include <clang/AST/Attr.h>
#include <clang/AST/RecordLayout.h>
#include <algorithm>
#include <clang/AST/RecursiveASTVisitor.h>
#include <clang/Basic/SourceManager.h>
#include <clang/Basic/Version.h>
#include <clang/Frontend/CompilerInstance.h>
#include <clang/Frontend/FrontendActions.h>
#if __has_include(<clang/UnifiedSymbolResolution/USRGeneration.h>)
#include <clang/UnifiedSymbolResolution/USRGeneration.h>
#else
#include <clang/Index/USRGeneration.h>
#endif
#include <clang/Lex/Lexer.h>
#include <clang/Tooling/Tooling.h>
#include <llvm/Support/JSON.h>
#include <llvm/Support/MemoryBuffer.h>
#include <llvm/Support/raw_ostream.h>

namespace {
using namespace clang;
namespace json = llvm::json;
std::string usr(const Decl *decl) {
    llvm::SmallString<128> data;
    if (!decl || index::generateUSRForDecl(decl, data))
        return {};
    return data.str().str();
}
struct Visitor : RecursiveASTVisitor<Visitor> {
    ASTContext &context;
    SourceManager &sm;
    json::Array symbols, refs, calls;
    std::string owner, ownerUsr;

    explicit Visitor(ASTContext &ctx) : context(ctx), sm(ctx.getSourceManager()) {}
    bool main_file(SourceLocation pos) {
        return pos.isValid() && sm.isWrittenInMainFile(sm.getExpansionLoc(pos));
    }
    bool TraverseDecl(Decl *d) {
        if (!d || d->isImplicit())
            return true;
        if (!isa<TranslationUnitDecl>(d) && !main_file(d->getBeginLoc()))
            return true;
        auto prev = owner, oldUsr = ownerUsr;
        if (auto f = dyn_cast<FunctionDecl>(d)) {
            owner = f->getQualifiedNameAsString();
            ownerUsr = usr(f);
        }
        auto ok = RecursiveASTVisitor<Visitor>::TraverseDecl(d);
        owner = std::move(prev);
        ownerUsr = std::move(oldUsr);
        return ok;
    }
    std::string text(SourceRange range) {
        if (!range.isValid())
            return {};
        return Lexer::getSourceText(CharSourceRange::getTokenRange(range), sm,
                                    context.getLangOpts())
            .str();
    }
    json::Object place(SourceLocation pos) {
        auto p = sm.getExpansionLoc(pos);
        return llvm::json::Object{{"line", sm.getSpellingLineNumber(p)},
                                  {"column", sm.getSpellingColumnNumber(p)},
                                  {"offset", sm.getFileOffset(p)},
                                  {"macro", pos.isMacroID()}};
    }
    json::Object record_layout(const RecordDecl *decl) {
        const auto &layout = context.getASTRecordLayout(decl);
        json::Object value{{"sizeBytes", layout.getSize().getQuantity()},
                           {"dataBytes", layout.getDataSize().getQuantity()},
                           {"alignmentBytes", layout.getAlignment().getQuantity()},
                           {"union", decl->isUnion()},
                           {"packed", decl->hasAttr<PackedAttr>()}};
        json::Array members;
        for (const auto *field : decl->fields()) {
            json::Object info{
                {"name", field->getNameAsString()},
                {"type", field->getType().getAsString()},
                {"offsetBits", layout.getFieldOffset(field->getFieldIndex())},
                {"public", field->getAccess() != AS_private && field->getAccess() != AS_protected},
                {"noUniqueAddress", field->hasAttr<NoUniqueAddressAttr>()}};
            if (field->isBitField())
                info["widthBits"] = field->getBitWidthValue();
            else if (!field->getType()->isIncompleteType() &&
                     !field->getType()->isReferenceType() &&
                     !field->getType()->isVariablyModifiedType())
                info["typeBits"] = context.getTypeSize(field->getType());
            members.push_back(std::move(info));
        }
        value["fields"] = std::move(members);
        if (auto record = dyn_cast<CXXRecordDecl>(decl)) {
            value["triviallyCopyable"] = record->isTriviallyCopyable();
            value["standardLayout"] = record->isStandardLayout();
            value["polymorphic"] = record->isPolymorphic();
            json::Array bases;
            for (auto &spec : record->bases()) {
                auto base = spec.getType()->getAsCXXRecordDecl();
                if (!base)
                    continue;
                auto offset = spec.isVirtual() ? layout.getVBaseClassOffset(base)
                                               : layout.getBaseClassOffset(base);
                bases.push_back(json::Object{{"type", spec.getType().getAsString()},
                                             {"virtual", spec.isVirtual()},
                                             {"offsetBytes", offset.getQuantity()}});
            }
            value["bases"] = std::move(bases);
        }
        return value;
    }
    json::Array conversions(const CallExpr *expr, const FunctionDecl *decl) {
        json::Array list;
        unsigned position = 0;
        for (const Expr *argument : expr->arguments()) {
            json::Object item{{"from", argument->IgnoreParenImpCasts()->getType().getAsString()},
                              {"to", argument->getType().getAsString()},
                              {"default", isa<CXXDefaultArgExpr>(argument)}};
            if (decl && position < decl->getNumParams())
                item["parameter"] = decl->getParamDecl(position)->getType().getAsString();
            json::Array steps;
            for (auto *p = argument->IgnoreParens(); isa<ImplicitCastExpr>(p);) {
                auto *casted = cast<ImplicitCastExpr>(p);
                steps.push_back(casted->getCastKindName());
                p = casted->getSubExpr()->IgnoreParens();
            }
            std::reverse(steps.begin(), steps.end());
            item["casts"] = std::move(steps);
            list.push_back(std::move(item));
            ++position;
        }
        return list;
    }
    bool VisitNamedDecl(NamedDecl *d) {
        if (!main_file(d->getLocation()) || d->getDeclName().isEmpty() || d->isImplicit())
            return true;
        if (!isa<FunctionDecl, VarDecl, FieldDecl, RecordDecl, EnumDecl, EnumConstantDecl,
                 TypeAliasDecl, TypedefDecl, ConceptDecl, ClassTemplateDecl, FunctionTemplateDecl,
                 NamespaceDecl>(d))
            return true;
        auto row = place(d->getLocation());
        row["kind"] = d->getDeclKindName();
        row["name"] = d->getNameAsString();
        row["qualified"] = d->getQualifiedNameAsString();
        row["usr"] = usr(d);
        bool exported = d->isInExportDeclContext();
        for (auto ctx = d->getDeclContext(); ctx && !ctx->isTranslationUnit();
             ctx = ctx->getParent()) {
            if (ctx->isFunctionOrMethod()) {
                exported = false;
                break;
            }
            if (auto named = dyn_cast<NamedDecl>(ctx))
                exported |= named->isInExportDeclContext();
        }
        if (d->getAccess() == AS_private || d->getAccess() == AS_protected)
            exported = false;
        row["exported"] = exported;
        std::string type;
        if (auto value = dyn_cast<ValueDecl>(d))
            type = value->getType().getAsString();
        if (auto alias = dyn_cast<TypedefNameDecl>(d))
            type = alias->getUnderlyingType().getAsString();
        if (auto templ = dyn_cast<FunctionTemplateDecl>(d))
            type = templ->getTemplatedDecl()->getType().getAsString();
        row["type"] = type;
        if (auto *record = dyn_cast<RecordDecl>(d)) {
            if (record->isCompleteDefinition() && !record->isInvalidDecl() &&
                !record->isDependentType())
                row["layout"] = record_layout(record);
            else
                row["layoutUnavailable"] = record->isDependentType() ? "dependent" : "incomplete";
        }
        if (auto *variable = dyn_cast<VarDecl>(d);
            variable && variable->isConstexpr() && !variable->getType()->isDependentType()) {
            if (auto *evaluated = variable->getEvaluatedValue();
                evaluated && !evaluated->isAbsent())
                row["constant"] =
                    evaluated->getAsString(context, variable->getType()).substr(0, 2048);
        }
        if (auto *enumeration = dyn_cast<EnumConstantDecl>(d)) {
            llvm::SmallString<48> number;
            enumeration->getInitVal().toString(number, 10);
            row["constant"] = number.str().str();
        }
        if (auto *conceptDecl = dyn_cast<ConceptDecl>(d))
            row["constraint"] = text(conceptDecl->getConstraintExpr()->getSourceRange());
        if (auto *templ = dyn_cast<TemplateDecl>(d))
            if (auto *req = templ->getTemplateParameters()->getRequiresClause())
                row["constraint"] = text(req->getSourceRange());
        if (auto *f = dyn_cast<FunctionDecl>(d)) {
            if (const auto &req = f->getTrailingRequiresClause()) {
                const Expr *predicate = []<class T>(const T &value) -> const Expr * {
                    if constexpr (requires { value.ConstraintExpr; })
                        return value.ConstraintExpr;
                    else
                        return value;
                }(req);
                row["constraint"] = text(predicate->getSourceRange());
            }
        }
        if (d->hasAttrs()) {
            json::Array attrs;
            for (auto *attr : d->attrs()) {
                if (attr->isImplicit())
                    continue;
                auto spelling = text(attr->getRange());
                if (!spelling.empty())
                    attrs.push_back(spelling);
            }
            if (!attrs.empty())
                row["attributes"] = std::move(attrs);
        }

        if (auto fn = dyn_cast<FunctionTemplateDecl>(d)) {
            auto body = fn->getTemplatedDecl()->getBody();
            if (body)
                row["signature"] =
                    text(SourceRange(fn->getBeginLoc(), fn->getTemplatedDecl()->getEndLoc()))
                        .substr(0, text(SourceRange(fn->getBeginLoc(),
                                                    fn->getTemplatedDecl()->getEndLoc()))
                                       .find('{'));
        }
        bool defined = false;
        if (auto f = dyn_cast<FunctionDecl>(d)) {
            defined = f->isThisDeclarationADefinition();
            row["constexpr"] = f->isConstexpr();
            auto signature = text(f->getSourceRange());
            if (f->doesThisDeclarationHaveABody())
                signature = signature.substr(0, signature.find('{'));
            row["signature"] = signature.empty() ? f->getNameAsString() + " " + type : signature;
        } else if (auto tag = dyn_cast<TagDecl>(d))
            defined = tag->isThisDeclarationADefinition();
        else if (auto v = dyn_cast<VarDecl>(d))
            defined = v->isThisDeclarationADefinition() != VarDecl::DeclarationOnly;
        row["definition"] = defined;
        if (auto m = dyn_cast<CXXMethodDecl>(d)) {
            json::Array overrides;
            for (auto base : m->overridden_methods())
                overrides.push_back(json::Object{{"usr", usr(base)},
                                                 {"qualified", base->getQualifiedNameAsString()}});
            row["overrides"] = std::move(overrides);
        }
#if CLANG_VERSION_MAJOR >= 23
        if (auto comment = context.getRawCommentForAnyRedecl(static_cast<const Decl *>(d)))
#else
        if (auto comment = context.getRawCommentForDeclNoCache(d))
#endif
            row["comment"] = comment->getFormattedText(sm, context.getDiagnostics());
        symbols.push_back(std::move(row));
        return true;
    }
    void reference(SourceLocation where, const NamedDecl *decl) {
        if (!decl || !main_file(where))
            return;
        auto row = place(where);
        row["name"] = decl->getNameAsString();
        row["qualified"] = decl->getQualifiedNameAsString();
        row["usr"] = usr(decl);
        row["caller"] = owner;
        refs.push_back(std::move(row));
    }
    bool VisitDeclRefExpr(DeclRefExpr *expr) {
        reference(expr->getLocation(), expr->getDecl());
        return true;
    }
    bool VisitMemberExpr(MemberExpr *expr) {
        reference(expr->getMemberLoc(), expr->getMemberDecl());
        return true;
    }
    bool VisitTagTypeLoc(TagTypeLoc loc) {
        reference(loc.getNameLoc(), loc.getDecl());
        return true;
    }
    bool VisitCallExpr(CallExpr *expr) {
        if (!main_file(expr->getExprLoc()))
            return true;
        auto row = place(expr->getBeginLoc());
        row["macro"] = expr->getBeginLoc().isMacroID() || expr->getEndLoc().isMacroID() ||
                       expr->getExprLoc().isMacroID();
        auto decl = expr->getDirectCallee();
        row["caller"] = owner;
        row["callerUsr"] = ownerUsr;
        row["expression"] = text(expr->getSourceRange());
        row["direct"] = decl != nullptr;
        row["argumentConversions"] = conversions(expr, decl);
        row["adl"] = expr->usesADL();
        auto *callee = expr->getCallee()->IgnoreParenImpCasts();
        if (auto *name = dyn_cast<DeclRefExpr>(callee))
            row["multipleCandidates"] = name->hadMultipleCandidates();
        if (auto *name = dyn_cast<MemberExpr>(callee))
            row["multipleCandidates"] = name->hadMultipleCandidates();
        if (decl && decl->getPrimaryTemplate()) {
            row["primaryTemplate"] = usr(decl->getPrimaryTemplate());
            if (const auto *specialization = decl->getTemplateSpecializationArgs()) {
                json::Array arguments;
                for (const auto &arg : specialization->asArray()) {
                    std::string spelling;
                    llvm::raw_string_ostream os(spelling);
                    arg.print(context.getPrintingPolicy(), os, true);
                    arguments.push_back(os.str());
                }
                row["templateArguments"] = std::move(arguments);
            }
        }
        row["usr"] = usr(decl);
        row["qualified"] = decl ? decl->getQualifiedNameAsString() : "";
        row["name"] = decl ? decl->getNameAsString() : "";
        row["signature"] = decl ? decl->getType().getAsString() : "";
        if (auto method = dyn_cast_or_null<CXXMethodDecl>(decl))
            row["virtual"] = method->isVirtual();
        row["result"] = expr->getType().getAsString();
        auto end = Lexer::getLocForEndOfToken(sm.getExpansionLoc(expr->getEndLoc()), 0, sm,
                                              context.getLangOpts());
        if (main_file(end))
            row["endOffset"] = sm.getFileOffset(end);
        calls.push_back(std::move(row));
        return true;
    }
};
class Consumer final : public ASTConsumer {
  public:
    void HandleTranslationUnit(ASTContext &ctx) override {
        if (ctx.getDiagnostics().hasErrorOccurred())
            return;
        Visitor visitor(ctx);
        visitor.TraverseDecl(ctx.getTranslationUnitDecl());
        auto result = json::Object{{"schema", 1},
                                   {"clang", CLANG_VERSION_STRING},
                                   {"symbols", std::move(visitor.symbols)},
                                   {"references", std::move(visitor.refs)},
                                   {"calls", std::move(visitor.calls)}};
        llvm::outs() << json::Value(std::move(result)) << "\n";
    }
};
class Action final : public ASTFrontendAction {
    std::unique_ptr<ASTConsumer> CreateASTConsumer(CompilerInstance &, llvm::StringRef) override {
        return std::make_unique<Consumer>();
    }
};
} // namespace
int main(int argc, char **argv) {
    if (argc < 3) {
        llvm::errs() << "usage: cx-clang-worker <clang++> <source> [frontend flags]\n";
        return 2;
    }
    auto file = llvm::MemoryBuffer::getFile(argv[2]);
    if (!file) {
        llvm::errs() << file.getError().message() << "\n";
        return 2;
    }
    std::vector<std::string> flags(argv + 3, argv + argc);
    return clang::tooling::runToolOnCodeWithArgs(std::make_unique<Action>(), (*file)->getBuffer(),
                                                 flags, argv[2], argv[1])
               ? 0
               : 1;
}
