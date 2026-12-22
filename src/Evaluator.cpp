#include "Evaluator.h"
#include "Analyzer.h"
#include "Exception.h"

#include <ostream>
#include <stdexcept>
#include <utility>
#include <limits>

namespace {
    using namespace Datum_Utility;

    struct Fraction {
        long long num;
        long long den; // den > 0
    };
    
    long long gcd_ll(long long a, long long b) {
        if(a < 0) a = -a;
        if(b < 0) b = -b;
        while(b) {
            const long long t = a%b;
            a = b;
            b = t;
        }
        return a;
    }
    // 构造合法分数
    Fraction make_fraction(long long num, long long den) {
        if(den == 0)
            throw SchemeException::Evaluator_Error("division by zero");
        if(den < 0) {num = -num; den = -den;}
        if(num == 0) return {0, 1};
        const long long g = gcd_ll(num, den);
        return {num/g, den/g};
    }
    // Datum -> Fraction
    Fraction to_fraction(const Datum& datum) {
        if(datum.getType() == Datum_Type::D_Integer) {
            const auto d = std::static_pointer_cast<IntegerDatum>(datum.base);
            return {d->value, 1};
        }
        if(datum.getType() == Datum_Type::D_Rational) {
            const auto d = std::static_pointer_cast<RationalNumberDatum>(datum.base);
            return make_fraction(d->value.first, d->value.second);
        }
        throw SchemeException::Evaluator_Error("expected a number");
    }
    // Fraction -> Datum
    Datum from_fraction(Fraction f) {
        f = make_fraction(f.num, f.den);
        if(f.den == 1) {
            if(f.num < std::numeric_limits<int>::min() || f.num > std::numeric_limits<int>::max())
                throw SchemeException::Evaluator_Error("integer overflow");
            return Datum(std::make_shared<IntegerDatum>(static_cast<int>(f.num)));
        }
        if(f.num < std::numeric_limits<int>::min() || f.num > std::numeric_limits<int>::max() || f.den > std::numeric_limits<int>::max())
            throw SchemeException::Evaluator_Error("rational overflow");
        return Datum(std::make_shared<RationalNumberDatum>(std::make_pair(static_cast<int>(f.num), static_cast<int>(f.den))));
    }
    // Primitive : +
    Datum add_values(const std::vector<Datum>& args) {
        Fraction result{0, 1};
        for(const Datum& arg : args) {
            const Fraction f = to_fraction(arg);
            result = make_fraction(result.num * f.den + f.num * result.den, result.den * f.den);
        }
        return from_fraction(result);
    }
    // Primitive : -
    Datum subtract_values(const std::vector<Datum>& args) {
        if(args.empty())
            throw SchemeException::Evaluator_Error("- expects at least one argument");
        Fraction result = to_fraction(args[0]);
        if(args.size() == 1) {
            result = make_fraction(-result.num, result.den);
        } else {
            for(std::size_t i=1; i<args.size(); i++) {
                const Fraction f = to_fraction(args[i]);
                result = make_fraction(result.num * f.den - f.num * result.den, result.den * f.den);
            }
        }
        return from_fraction(result);
    }
    // Primitive : *
    Datum multiply_values(const std::vector<Datum>& args) {
        Fraction result{1, 1};
        for(const Datum& arg : args) {
            const Fraction f = to_fraction(arg);
            result = make_fraction(result.num * f.num, result.den * f.den);
        }
        return from_fraction(result);
    }
    // Primitive : /
    // 单参数 : 1/z1 ; 多参数 : z1/z2/z3/...
    Datum divide_values(const std::vector<Datum>& args) {
        if(args.empty())
            throw SchemeException::Evaluator_Error("/ expects at least one argument");
        Fraction result = to_fraction(args[0]);
        if(args.size() == 1) {
            if(result.num == 0)
                throw SchemeException::Evaluator_Error("division by zero");
            result = make_fraction(result.den, result.num);
        } else {
            for(std::size_t i=1; i<args.size(); i++) {
                const Fraction f = to_fraction(args[i]);
                if(f.num == 0)
                    throw SchemeException::Evaluator_Error("division by zero");
                result = make_fraction(result.num * f.den, result.den * f.num);
            }
        }
        return from_fraction(result);
    }
//---------------------------以上为 算数Primitive-------------------------------
//---------------------------以下为 比较Primitive-------------------------------
    // 构造bool
    Datum make_boolean(bool value) {return Datum(std::make_shared<BooleanDatum>(value));}
    // 比较分数
    int compare_fractions(const Fraction& a, const Fraction& b) {
        const long long left = a.num * b.den;
        const long long right = b.num * a.den;
        if(left < right) return -1;
        if(left > right) return 1;
        return 0;
    }
    // 比较的共同部分
    Datum compare_chain(const std::vector<Datum>& args, 
        std::function<bool(const Fraction&, const Fraction&)> relation,
        const char* name)
    {
        if(args.size() < 2)
            throw SchemeException::Evaluator_Error(std::string(name) + " expects at least two arguments");
        Fraction prev = to_fraction(args[0]);
        bool result = true;
        for(std::size_t i=1; i<args.size(); i++) {
            const Fraction cur = to_fraction(args[i]);
            if(!relation(prev, cur)) result = false;
            prev = cur;
        }
        return make_boolean(result);
    }
    // Primitive : =
    Datum equal_values(const std::vector<Datum>& args) {
        return compare_chain(args,
            [](const Fraction& a, const Fraction& b) { return compare_fractions(a, b) == 0; },
            "=");
     }
    // Primitive : -
    Datum less_values(const std::vector<Datum>& args) {
        return compare_chain(args,
            [](const Fraction& a, const Fraction& b) { return compare_fractions(a, b) < 0; },
            "<");
    }
    // Primitive : >
    Datum greater_values(const std::vector<Datum>& args) {
        return compare_chain(args,
            [](const Fraction& a, const Fraction& b) { return compare_fractions(a, b) > 0; },
            ">");
    }
    // Primitive : <=
    Datum less_equal_values(const std::vector<Datum>& args) {
        return compare_chain(args,
            [](const Fraction& a, const Fraction& b) { return compare_fractions(a, b) <= 0; },
            "<=");
    }
    // Primitive : >=
    Datum greater_equal_values(const std::vector<Datum>& args) {
        return compare_chain(args,
            [](const Fraction& a, const Fraction& b) { return compare_fractions(a, b) >= 0; },
            ">=");
    }
//----------------------------以上为 比较Primitive-------------------------------
//----------------------------以下为 列表相关Primitive---------------------------
    // 检查固定参数个数
    void require_arity(const std::vector<Datum>& args, std::size_t expected, const char* name) {
        if(args.size() != expected)
            throw SchemeException::Evaluator_Error(std::string(name) + " expects " + std::to_string(expected) + " arguments.");
    }
    // cons : (cons a b) -> Pair(a, b)
    Datum cons_values(const std::vector<Datum>& args) {
        require_arity(args, 2, "cons");
        return Datum(std::make_shared<PairDatum>(std::make_pair(args[0], args[1])));
    }
    // car
    Datum car_values(const std::vector<Datum>& args) {
        require_arity(args, 1, "car");
        if(args[0].getType() != Datum_Type::D_Pair)
            throw SchemeException::Evaluator_Error("car expects a pair");
        const auto p = std::static_pointer_cast<PairDatum>(args[0].base);
        return p->value.first;
    }
    // cdr
    Datum cdr_values(const std::vector<Datum>& args) {
        require_arity(args, 1, "cdr");
        if(args[0].getType() != Datum_Type::D_Pair)
            throw SchemeException::Evaluator_Error("cdr expects a pair");
        const auto p = std::static_pointer_cast<PairDatum>(args[0].base);
        return p->value.second;
    }
    // list : 参数为0个或多个, 构造以Nil结尾的列表
    Datum list_values(const std::vector<Datum>& args) {
        Datum result = NilAccessor::nil_datum();
        for(std::size_t i=args.size(); i>0; i--) { // 倒序构造
            result = Datum(std::make_shared<PairDatum>(std::make_pair(args[i-1], result)));
        }
        return result;
    }
    // pair?
    Datum pair_p(const std::vector<Datum>& args) {
        require_arity(args, 1, "pair?");
        return make_boolean(args[0].getType() == Datum_Type::D_Pair);
    }
    // null?
    Datum null_p(const std::vector<Datum>& args) {
        require_arity(args, 1, "null?");
        return make_boolean(args[0].getType() == Datum_Type::D_NIL);
    }
    // list?
    Datum list_p(const std::vector<Datum>& args) {
        require_arity(args, 1, "list?");
        Datum current = args[0];
        while(current.getType() == Datum_Type::D_Pair) {
            const auto p = std::static_pointer_cast<PairDatum>(current.base);
            current = p->value.second;
        }
        return make_boolean(current.getType() == Datum_Type::D_NIL);
    }
//---------------------------------以上为列表相关-------------------------------
//---------------------------------以下为剩余4个谓词----------------------------
    // not
    Datum not_values(const std::vector<Datum>& args) {
        require_arity(args, 1, "not");
        const bool is_false = (args[0].getType() == Datum_Type::D_Boolean) && (!std::static_pointer_cast<BooleanDatum>(args[0].base)->value);
        return make_boolean(is_false);
    }
    // boolean?
    Datum boolean_p(const std::vector<Datum>& args) {
        require_arity(args, 1, "boolean?");
        return make_boolean(args[0].getType() == Datum_Type::D_Boolean);
    }
    // number?
    Datum number_p(const std::vector<Datum>& args) {
        require_arity(args, 1, "number?");
        return make_boolean((args[0].getType() == Datum_Type::D_Integer) || (args[0].getType() == Datum_Type::D_Rational));
    }
    // symbol?
    Datum symbol_p(const std::vector<Datum>& args) {
        require_arity(args, 1, "symbol?");
        return make_boolean(args[0].getType() == Datum_Type::D_Symbol);
    }
//--------------------------------以下为eq? & equal?------------------------------
    bool is_number(const Datum& datum) {
        return datum.getType() == Datum_Type::D_Integer || datum.getType() == Datum_Type::D_Rational;
    }
    // 判断一些datum对应的值是否相同
    template<typename T>
    bool same_value(const Datum& a, const Datum& b) {
        return std::static_pointer_cast<T>(a.base)->value == std::static_pointer_cast<T>(b.base)->value;
    }
    // eq?
    bool eq_datum(const Datum& a, const Datum& b) {
        if(a.getType() != b.getType()) return false;
        switch(a.getType()) {
            case Datum_Type::D_Integer : return same_value<IntegerDatum>(a, b);
            case Datum_Type::D_Boolean : return same_value<BooleanDatum>(a, b);
            case Datum_Type::D_Symbol : return same_value<SymbolDatum>(a, b);
            default : return a.base.get() == b.base.get();
        }
    }
    Datum eq_p(const std::vector<Datum>& args) {
        require_arity(args, 2, "eq?");
        return make_boolean(eq_datum(args[0], args[1]));
    }
    // equal?
    bool equal_datum(const Datum& a, const Datum& b) {
        if(is_number(a) && is_number(b)) {
            const Fraction x = to_fraction(a);
            const Fraction y=  to_fraction(b);
            return x.num * y.den == y.num * x.den;
        }
        if(a.getType() != b.getType()) return false;
        switch(a.getType()) {
            case Datum_Type::D_Boolean : return same_value<BooleanDatum>(a, b);
            case Datum_Type::D_Character : return same_value<CharacterDatum>(a, b);
            case Datum_Type::D_String : return same_value<StringDatum>(a, b);
            case Datum_Type::D_Symbol : return same_value<SymbolDatum>(a, b);
            case Datum_Type::D_Pair : {
                const auto x = std::static_pointer_cast<PairDatum>(a.base);
                const auto y = std::static_pointer_cast<PairDatum>(b.base);
                return equal_datum(x->value.first, y->value.first) && equal_datum(x->value.second, y->value.second);
            }
            case Datum_Type::D_NIL : return true;
            case Datum_Type::D_Primitive :
            case Datum_Type::D_Closure:
                return a.base.get() == b.base.get();
            default : return a.base.get() == b.base.get();
        }
    }
    Datum eqaul_p(const std::vector<Datum>& args) {
        require_arity(args, 2, "equal?");
        return make_boolean(equal_datum(args[0], args[1]));
    }
//------------------------------以下为输出-----------------------------
    // write
    Datum write_values(const std::vector<Datum>& args) {
        require_arity(args, 1, "write");
        args[0].base->write(std::cout);
        return Datum(std::make_shared<VoidDatum>());
    }
    // newline
    Datum newline_values(const std::vector<Datum>& args) {
        require_arity(args, 0, "newline");
        std::cout << '\n';
        return Datum(std::make_shared<VoidDatum>());
    }
}

namespace Evaluator {
    EvalResult::EvalResult(Datum value) : result(std::move(value)) {}
    EvalResult::EvalResult(TailCall call) : result(std::move(call)) {}
    EvalResult EvalResult::tail_call(Datum procedure, std::vector<Datum> arguments,
                                     std::shared_ptr<Env> environment)
    {
        return TailCall{std::move(procedure), std::move(arguments), std::move(environment)};
    }

    ProcedureDatum::ProcedureDatum(Datum_Type type) : DatumBase(type) {}
    void ProcedureDatum::write(std::ostream& output) const { output << "#<procedure>"; }

    PrimitiveProcedure::PrimitiveProcedure(
        std::string name, std::function<Datum(const std::vector<Datum>&)> function)
        : ProcedureDatum(Datum_Type::D_Primitive), name(std::move(name)),
          function(std::move(function)) {}
    EvalResult PrimitiveProcedure::apply(const std::vector<Datum>& arguments, Env&) const {
        // Evaluation: validate arguments and invoke the primitive.
        return EvalResult(function(arguments));
    }

    ClosureProcedure::ClosureProcedure(std::vector<std::string> parameters,
                                       std::optional<std::string> rest_parameter,
                                       std::vector<ASTNode> body,
                                       std::shared_ptr<Env> captured_environment)
        : ProcedureDatum(Datum_Type::D_Closure), parameters(std::move(parameters)),
          rest_parameter(std::move(rest_parameter)), body(std::move(body)),
          captured_environment(std::move(captured_environment)) {}
    EvalResult ClosureProcedure::apply(const std::vector<Datum>& arguments, Env&) const {
        // Evaluation: bind arguments in the captured lexical environment.
        if(arguments.size() < parameters.size())
            throw SchemeException::Evaluator_Error("too few arguments");
        if(!rest_parameter.has_value() && arguments.size() != parameters.size())
            throw SchemeException::Evaluator_Error("wrong number of arguments");

        auto call_env = std::make_shared<Env>(captured_environment);
        for(std::size_t i=0; i<parameters.size(); i++)
            call_env->add(arguments[i]);
        if(rest_parameter.has_value()) {
            Datum rest = NilAccessor::nil_datum();
            for(std::size_t i=arguments.size(); i>parameters.size(); i--)
                rest = Datum(std::make_shared<PairDatum>(std::make_pair(arguments[i-1], rest)));
            call_env->add(rest);
        }
        if(body.empty())
            throw SchemeException::Evaluator_Error("empty closure body");
        for(std::size_t i=0; i+1 < body.size(); i++)
            evaluate(*body[i].get(), *call_env, false);
        return body.back()->eval(*call_env, true);
    }

    Datum evaluate(const ASTNodeBase& node, Env& env, bool tail_position) {
        // Evaluation: evaluate an AST, including tail calls if implemented.
        const EvalResult result = node.eval(env, tail_position);
        const Datum* value = std::get_if<Datum>(&result.result);
        if(value) return *value;
        const TailCall& call = std::get<TailCall>(result.result);
        return apply(call.procedure, call.arguments, *call.environment);
    }

    Datum apply(const Datum& procedure, const std::vector<Datum>& arguments, Env& env) {
        // Evaluation: validate and invoke a procedure.
        Datum current_procedure = procedure;
        std::vector<Datum> current_arguments = arguments;
        Env* current_env = &env;
        std::shared_ptr<Env> current_env_holder;
        while(1) {
            if(current_procedure.getType() != Datum_Type::D_Primitive && current_procedure.getType() != Datum_Type::D_Closure)
                throw SchemeException::Evaluator_Error("attempt to call a non-procedure");
            const auto callee = std::static_pointer_cast<ProcedureDatum>(current_procedure.base);
            EvalResult result = callee->apply(current_arguments, *current_env);
            const Datum* value = std::get_if<Datum>(&result.result);
            if(value) return *value;
            TailCall& call = std::get<TailCall>(result.result);
            current_procedure = std::move(call.procedure);
            current_arguments = std::move(call.arguments);
            current_env_holder = std::move(call.environment);
            current_env = current_env_holder.get();
        } 
    }

    std::shared_ptr<Env> make_global_environment(CompileEnv& compile_env) {
        // Evaluation: install primitive names and values in matching slots.
        auto env = std::make_shared<Env>();
        auto add_primitive = [&](const std::string& name, std::function<Datum(const std::vector<Datum>&)> fn) {
            compile_env.add(name);
            env->add(Datum(std::make_shared<PrimitiveProcedure>(name, std::move(fn))));
        };

        add_primitive("+", add_values);
        add_primitive("-", subtract_values);
        add_primitive("*", multiply_values);
        add_primitive("/", divide_values);

        add_primitive("=", equal_values);
        add_primitive("<", less_values);
        add_primitive(">", greater_values);
        add_primitive("<=", less_equal_values);
        add_primitive(">=", greater_equal_values);

        add_primitive("cons", cons_values);
        add_primitive("car", car_values);
        add_primitive("cdr", cdr_values);
        add_primitive("list", list_values);
        add_primitive("null?", null_p);
        add_primitive("pair?", pair_p);
        add_primitive("list?", list_p);
        
        add_primitive("not", not_values);
        add_primitive("boolean?", boolean_p);
        add_primitive("number?", number_p);
        add_primitive("symbol?", symbol_p);

        add_primitive("eq?", eq_p);
        add_primitive("equal?", eqaul_p);

        add_primitive("write", write_values);
        add_primitive("newline", newline_values);

        return env;
    }
}
