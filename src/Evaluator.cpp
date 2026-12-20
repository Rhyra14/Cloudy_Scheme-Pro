#include "Evaluator.h"
#include "Analyzer.h"
#include "Exception.h"

#include <ostream>
#include <stdexcept>
#include <utility>

namespace {
    [[noreturn]] void evaluation_not_implemented()
    {
        throw std::logic_error("TODO Evaluation: evaluator is not implemented");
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
        if(!value)
            throw SchemeException::Evaluator_Error("tail calls are not implemented yet");
        return *value;
    }

    Datum apply(const Datum& procedure, const std::vector<Datum>& arguments, Env& env) {
        // Evaluation: validate and invoke a procedure.
        if(procedure.getType() != Datum_Type::D_Primitive && procedure.getType() != Datum_Type::D_Closure)
            throw SchemeException::Evaluator_Error("attempt to call a non-procedure");
        const auto callee = std::static_pointer_cast<ProcedureDatum>(procedure.base);
        const EvalResult result = callee->apply(arguments, env);
        const Datum* value = std::get_if<Datum>(&result.result);
        if(!value)
            throw SchemeException::Evaluator_Error("tail calls are not implemented yet");
        return *value;
    }

    std::shared_ptr<Env> make_global_environment(CompileEnv&) {
        // Evaluation: install primitive names and values in matching slots.
        return std::make_shared<Env>();
    }
}
