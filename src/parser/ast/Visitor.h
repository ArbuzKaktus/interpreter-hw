class IdentifierExpr;
class LiteralExpr;
class BinaryExpr;
class CallExpr;
class IndexExpr;
class LengthExpr;
class ListExpr;
class MapExpr;
class ConstructorExpr;

class BlockStmt;
class ReadStmt;
class WriteStmt;
class ExprStmt;
class AssignStmt;
class WhileStmt;
class DoWhileStmt;
class ForStmt;
class IfStmt;
class SkipStmt;
class ReturnStmt;
class ScopeStmt;
class SwitchStmt;

struct WildcardPattern;
struct NamePattern;
struct LiteralPattern;
struct AsPattern;
struct SequencePattern;
struct ConstructorPattern;
struct TypePattern;
struct NestedPattern;



class NodeVisitor {
public:
    virtual ~NodeVisitor() = default;

    virtual void Visit(IdentifierExpr&) = 0;
    virtual void Visit(LiteralExpr&) = 0;
    virtual void Visit(BinaryExpr&) = 0;
    virtual void Visit(CallExpr&) = 0;
    virtual void Visit(IndexExpr&) = 0;
    virtual void Visit(LengthExpr&) = 0;
    virtual void Visit(ListExpr&) = 0;
    virtual void Visit(MapExpr&) = 0;
    virtual void Visit(ConstructorExpr&) = 0;

    virtual void Visit(BlockStmt&) = 0;
    virtual void Visit(ReadStmt&) = 0;
    virtual void Visit(WriteStmt&) = 0;
    virtual void Visit(ExprStmt&) = 0;
    virtual void Visit(AssignStmt&) = 0;
    virtual void Visit(WhileStmt&) = 0;
    virtual void Visit(DoWhileStmt&) = 0;
    virtual void Visit(ForStmt&) = 0;
    virtual void Visit(IfStmt&) = 0;
    virtual void Visit(SkipStmt&) = 0;
    virtual void Visit(ReturnStmt&) = 0;
    virtual void Visit(ScopeStmt&) = 0;
    virtual void Visit(SwitchStmt&) = 0;

    virtual void Visit(WildcardPattern&) = 0;
    virtual void Visit(NamePattern&) = 0;
    virtual void Visit(LiteralPattern&) = 0;
    virtual void Visit(AsPattern&) = 0;
    virtual void Visit(SequencePattern&) = 0;
    virtual void Visit(ConstructorPattern&) = 0;
    virtual void Visit(TypePattern&) = 0;
    virtual void Visit(NestedPattern&) = 0;
};
