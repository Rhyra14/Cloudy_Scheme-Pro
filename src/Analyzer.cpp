#include "Analyzer.h"
#include "Exception.h"

#include <utility>
#include <unordered_set>

namespace AST {
    ASTNode::ASTNode(ASTNodeBase* value) : root(value) {}
    ASTNode::ASTNode(std::shared_ptr<ASTNodeBase> value) : root(std::move(value)) {}
    ASTNodeBase* ASTNode::operator->() const { return root.get(); }
    ASTNodeBase& ASTNode::operator*() const { return *root; }
    ASTNodeBase* ASTNode::get() const { return root.get(); }
}

namespace Analyzer {
    namespace {
        using namespace Datum_Utility;
        using Frame::CompileEnv;

        // AST节点的公共基类
        class NodeBase : public AST::ASTNodeBase {
            public :
                Evaluator::EvalResult eval(Frame::Env&, bool) const {
                    throw SchemeException::Evaluator_Error("not implemented");
                }
        };

        // 字面量
        class LiteralNode : public NodeBase {
            Datum value_;
            public :
                explicit LiteralNode(Datum value) : value_(std::move(value)) {}

                Evaluator::EvalResult eval(Frame::Env&, bool) const override{
                    return Evaluator::EvalResult(value_);
                }
        };

        // quote, 原样保存
        class QuoteNode : public NodeBase {
            Datum value_;
            public :
                explicit QuoteNode(Datum value) : value_(std::move(value)) {}

                Evaluator::EvalResult eval(Frame::Env&, bool) const override {
                    return Evaluator::EvalResult(value_);
                }
        };

        // 变量引用, 存(depth, index)
        // 存位置不求值, Evaluator阶段根据位置取值
        class VariableNode : public NodeBase {
            int depth_, index_;
            public:
                VariableNode(int depth, int index) : depth_(depth), index_(index) {}

                Evaluator::EvalResult eval(Frame::Env& env, bool) const override {
                    return Evaluator::EvalResult(env.get(depth_, index_));
                }
        };

        // If
        class IfNode : public NodeBase {
            AST::ASTNode test_;
            AST::ASTNode consequent_;
            std::optional<AST::ASTNode> alternative_;
            public :
                IfNode(AST::ASTNode test, AST::ASTNode consequent, std::optional<AST::ASTNode> alternative)
                : test_(std::move(test)), consequent_(std::move(consequent)), alternative_(std::move(alternative)) {}

                Evaluator::EvalResult eval(Frame::Env& env, bool tail_position) const override {
                    const Datum condition = Evaluator::evaluate(*test_.get(), env, false);
                    const bool is_false = (condition.getType() == Datum_Type::D_Boolean) && (!std::static_pointer_cast<BooleanDatum>(condition.base)->value);
                    if(is_false) {
                        if(alternative_.has_value())
                            return (*alternative_)->eval(env, tail_position);
                        return Evaluator::EvalResult(Datum(std::make_shared<VoidDatum>()));
                    }
                    return consequent_->eval(env, tail_position);
                }
        };

        // (begin e1 e2)
        class BeginNode : public NodeBase {
            std::vector<AST::ASTNode> body_;
            public :
                explicit BeginNode(std::vector<AST::ASTNode> body) : body_(std::move(body)) {}

                Evaluator::EvalResult eval(Frame::Env& env, bool tail_position) const override {
                    if(body_.empty())
                        throw SchemeException::Evaluator_Error("empty begin");
                    for(std::size_t i=0; i+1<body_.size(); i++)
                        (void)Evaluator::evaluate(*body_[i].get(), env, false);
                    return body_.back()->eval(env, tail_position);
                }
        };

        // (define name value)
        class DefineNode : public NodeBase {
            std::string name_;
            AST::ASTNode value_;
            public :
                DefineNode(std::string name, AST::ASTNode value) : name_(std::move(name)), value_(std::move(value)) {}

                Evaluator::EvalResult eval(Frame::Env& env, bool) const override {
                    const Datum value = Evaluator::evaluate(*value_.get(), env, false);
                    env.add(value);
                    return Evaluator::EvalResult(Datum(std::make_shared<VoidDatum>()));
                }
        };

        // (set! name value)
        // set修改一个已经存在的绑定, 需要记录x的(depth, index)
        class SetNode : public NodeBase {
            int depth_, index_;
            AST::ASTNode value_;
            public :
                SetNode(int depth, int index, AST::ASTNode value) : depth_(depth), index_(index), value_(std::move(value)) {}

                Evaluator::EvalResult eval(Frame::Env& env, bool) const override {
                    const Datum value = Evaluator::evaluate(*value_.get(), env, false);
                    env.set(depth_, index_, value);
                    return Evaluator::EvalResult(Datum(std::make_shared<VoidDatum>()));
                }
        };

        // lamda
        class LambdaNode : public NodeBase {
            std::vector<std::string> parameter_;
            std::optional<std::string> rest_; // 用optional可以灵活处理rest存在/不存在的情形
            std::vector<AST::ASTNode> body_;
            public : 
                LambdaNode(std::vector<std::string> parameter, std::optional<std::string> rest, std::vector<AST::ASTNode> body)
                : parameter_(std::move(parameter)), rest_(std::move(rest)), body_(std::move(body)) {}

                Evaluator::EvalResult eval(Frame::Env& env, bool) const override {
                    auto closure = std::make_shared<Evaluator::ClosureProcedure>(parameter_, rest_, body_, env.shared_from_this());
                    return Evaluator::EvalResult(Datum(closure));
                }
        };
        
        // 普通调用(operator, operand)
        class CallNode : public NodeBase {
            AST::ASTNode function_;
            std::vector<AST::ASTNode> arguments_;
            public :
                CallNode(AST::ASTNode function, std::vector<AST::ASTNode> arguments) : function_(std::move(function)), arguments_(std::move(arguments)) {}

                Evaluator::EvalResult eval(Frame::Env& env, bool tail_position) const override {
                    const Datum procedure = Evaluator::evaluate(*function_.get(), env, false);
                    std::vector<Datum> arguments;
                    for(const auto& argument : arguments_)
                        arguments.push_back(Evaluator::evaluate(*argument.get(), env, false));
                    if(!tail_position) {
                        const Datum result = Evaluator::apply(procedure, arguments, env);
                        return Evaluator::EvalResult(result);
                    }
                    return Evaluator::EvalResult::tail_call(procedure, std::move(arguments), env.shared_from_this());
                    
                }
        };
    //以上为AST中的不同类型node
// -----------------------------------------------------------------------------------------------------------------------------------------------
    //以下为工具函数
        // 从SymbolDatum中取出字符串(name)
        std::string symbol_name(const Datum& datum) {
            return std::static_pointer_cast<SymbolDatum>(datum.base)->value;
        }

        // 把list拆成vector<Datum>
        // 若为improper list 直接报错
        std::vector<Datum> list_to_vector(const Datum& list, const std::string& context) {
            std::vector<Datum> datum;
            Datum current = list;
            while(current.getType() == Datum_Type::D_Pair) {
                const auto pair = std::static_pointer_cast<PairDatum>(current.base);
                datum.push_back(pair->value.first); // car
                current = pair->value.second; // cdr
            }
            if(current.getType() != Datum_Type::D_NIL) {
                throw SchemeException::Analyzer_Error("improper list in " + context);
            }
            return datum;
        }

        // 辅助解析lambda
        struct Formals {
            std::vector<std::string> parameters;
            std::optional<std::string> rest;
        };

        AST::ASTNode analyze_datum(const Datum& datum, CompileEnv& env);

        // 解析lambda的形参部分
        // 支持 () ; (x y) ; (x . rest) ; args
        Formals parse_formals(const Datum& formals) {
            Formals result;
            std::unordered_set<std::string> remark; // 记录已经出现过的名字
            Datum current = formals;
            // (i) (lambda args) -> args为rest
            if(current.getType() == Datum_Type::D_Symbol) {
                result.rest = symbol_name(current);
                return result;
            }
            // (ii) 形参是pair链
            // 依次拆开就行
            while(current.getType() == Datum_Type::D_Pair) {
                const auto pair = std::static_pointer_cast<PairDatum>(current.base);
                if(pair->value.first.getType() != Datum_Type::D_Symbol)
                    throw SchemeException::Analyzer_Error("lambda parameter must be a symbol");
                const std::string name = symbol_name(pair->value.first);
                if(!remark.insert(name).second) // 已经出现过
                    throw SchemeException::Analyzer_Error("duplicate lambda parameter: " + name);
                result.parameters.push_back(name);
                current = pair->value.second;
            }
            // 分情况讨论链尾
            // rest or Nil or Exception
            if(current.getType() == Datum_Type::D_Symbol) {
                const std::string name = symbol_name(current);
                if(!remark.insert(name).second)
                    throw SchemeException::Analyzer_Error("duplicate lambda parameter: " + name);
                result.rest = name; 
            } else if(current.getType() != Datum_Type::D_NIL){
                throw SchemeException::Analyzer_Error("invalid lambda parameter list");
            }
            return result;
        }

        // 构造LambdaNode, lambda & define的函数简写都需要
        AST::ASTNode make_lambda(const Formals& formals, const std::vector<Datum>& items, CompileEnv& env) {
            std::vector<std::string> locals = formals.parameters;
            if(formals.rest.has_value()) locals.push_back(*formals.rest);

            CompileEnv child(&env, locals); // child的parent是env
            std::vector<AST::ASTNode> body;
            for(std::size_t i=2; i<items.size(); i++) 
                body.push_back(analyze_datum(items[i], child));
            return AST::ASTNode(std::make_shared<LambdaNode>(formals.parameters, formals.rest, std::move(body)));
        }

        // 解析define
        //(define name value) or (define (...) body...)
        AST::ASTNode analyze_define(const std::vector<Datum>& items, CompileEnv& env) {
            if(items.size() < 3)
                throw SchemeException::Analyzer_Error("invalid define");
            const Datum& target = items[1];
            std::string name;
            // 需区分是否为函数简写
            bool function_form = false;
            Formals formals;
            if(target.getType() == Datum_Type::D_Symbol) { // define name value
                if(items.size() != 3)
                    throw SchemeException::Analyzer_Error("invalid define");
                name = symbol_name(target);
            } else if(target.getType() == Datum_Type::D_Pair) { // 函数简写
                function_form = true;
                const auto pair = std::static_pointer_cast<PairDatum>(target.base);
                if(pair->value.first.getType() != Datum_Type::D_Symbol)
                    throw SchemeException::Analyzer_Error("define function name must be a symbol");
                name = symbol_name(pair->value.first);
                formals = parse_formals(pair->value.second); // cdr是形参表, parse即可
            } else {
                throw SchemeException::Analyzer_Error("define target must be a symbol");
            }

            // 检查define的位置
            if(!env.is_global())
                throw SchemeException::Analyzer_Error("define is only allowed at global level");
            if(env.resolve(name).first != -1)
                throw SchemeException::Double_Definition("duplicate definiton: " + name);
            env.add(name);
            try { // 支持递归定义过程, 因此先绑定变量, 如果出错再回滚删掉变量
                AST::ASTNode value = function_form ? make_lambda(formals, items, env) : analyze_datum(items[2], env);
                return AST::ASTNode(std::make_shared<DefineNode>(name, std::move(value)));
            } catch (...) {
                env.remove_last();
                throw ;
            }
        }

        // 递归分析datum
        AST::ASTNode analyze_datum(const Datum& datum, CompileEnv& env) {
            switch(datum.getType()) {
                case Datum_Type::D_Boolean :
                case Datum_Type::D_Integer :
                case Datum_Type::D_Rational :
                case Datum_Type::D_Character :
                case Datum_Type::D_String : // 字面量不求值直接包装
                    return AST::ASTNode(std::make_shared<LiteralNode>(datum));
                
                case Datum_Type::D_Symbol : {
                    // 变量, 要查(depth, index)
                    const std::string name = symbol_name(datum);
                    const auto address = env.resolve(name);
                    if(address.first < 0)
                        throw SchemeException::Analyzer_Error("unbound variable: " + name);
                    return AST::ASTNode(std::make_shared<VariableNode>(address.first, address.second));
                }

                case Datum_Type::D_Pair : {
                    const std::vector<Datum> items = list_to_vector(datum, "expression");
                    if(items[0].getType() == Datum_Type::D_Symbol) {
                        const std::string head = symbol_name(items[0]);
                        if(head == "quote") {
                            if(items.size() != 2)
                                throw SchemeException::Analyzer_Error("quote expects exactly one datum");
                            return AST::ASTNode(std::make_shared<QuoteNode>(items[1]));
                        }
                        if(head == "if") {
                            if(items.size() != 3 && items.size() != 4) 
                                throw SchemeException::Analyzer_Error("if expects 2 or 3 operands");
                            AST::ASTNode test = analyze_datum(items[1], env);
                            AST::ASTNode consequent = analyze_datum(items[2], env);
                            std::optional<AST::ASTNode> alternative;
                            if(items.size() == 4) {
                                alternative = analyze_datum(items[3], env);
                            }
                            return AST::ASTNode(std::make_shared<IfNode>(std::move(test), std::move(consequent), std::move(alternative)));
                        }
                        if(head == "begin") {
                            if(items.size() < 2)
                                throw SchemeException::Analyzer_Error("begin expects at least one expression");
                            std::vector<AST::ASTNode> body;
                            for(std::size_t i=1; i<items.size(); i++)
                                body.push_back(analyze_datum(items[i], env));
                            return AST::ASTNode(std::make_shared<BeginNode>(body));
                        }
                        if(head == "define") {
                            return analyze_define(items, env);
                        }
                        if(head == "set!") {
                            if(items.size() != 3) 
                                throw SchemeException::Analyzer_Error("set! expects a name and an expression");
                            if(items[1].getType() != Datum_Type::D_Symbol)
                                throw SchemeException::Analyzer_Error("set! target must be a symbol");
                            const std::string name = symbol_name(items[1]);
                            const auto address = env.resolve(name);
                            if(address.first < 0)
                                throw SchemeException::Analyzer_Error("set! of unbound variable: " + name);
                            AST::ASTNode value = analyze_datum(items[2], env);
                            return AST::ASTNode(std::make_shared<SetNode>(address.first, address.second, value));
                        }
                        if(head == "lambda") {
                            if(items.size() < 3)
                                throw SchemeException::Analyzer_Error("lambda expects formals and a body");
                            const Formals formals = parse_formals(items[1]);
                            return make_lambda(formals, items, env);
                        }
                    }  
                    // 普通调用 (operator, operand)
                    AST::ASTNode function = analyze_datum(items[0], env);
                    std::vector<AST::ASTNode> arguments;
                    for(std::size_t i=1; i<items.size(); i++)
                        arguments.push_back(analyze_datum(items[i], env));
                    return AST::ASTNode(std::make_shared<CallNode>(std::move(function), std::move(arguments)));
                }

                default :
                    throw SchemeException::Analyzer_Error("invalid expression");
            }
        }
    }
    AST::ASTNode analyze(const Datum_Utility::Datum& datum, Frame::CompileEnv& env)
    {
        // Analyzer: design the AST and analyze the core language.
        return analyze_datum(datum, env);
    }
}
