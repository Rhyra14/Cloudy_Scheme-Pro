#include "Expander.h"
#include "Exception.h"
#include <string>
#include <unordered_map>
#include <vector>

namespace {
    using namespace Datum_Utility;

    // 该SymbolDatum名字是否为name
    bool is_symbol_name(const Datum& datum, const std::string& name) {
        if(datum.getType() != Datum_Type::D_Symbol) return false;
        const auto symbol = std::static_pointer_cast<SymbolDatum>(datum.base);
        return symbol->value == name;
    }
    // 创建SymbolDatum
    Datum make_symbol(const std::string& name) {return Datum(std::make_shared<SymbolDatum>(name));}
    // 创建PairDatum
    Datum make_pair(const Datum& car, const Datum& cdr) {return Datum(std::make_shared<PairDatum>(std::make_pair(car, cdr)));}
    // 构建BooleanDatum
    Datum make_boolean(bool value) {return Datum(std::make_shared<BooleanDatum>(value));}
    // 创建proper list
    Datum make_list(const std::vector<Datum>& datum) {
        Datum result = NilAccessor::nil_datum();
        for(std::size_t i=datum.size(); i>0; i--)
            result = make_pair(datum[i-1], result);
        return result;
    }
    // 把proper list拆成每个datum
    std::vector<Datum> list_datum(const Datum& list, const std::string& context) {
        std::vector<Datum> datum;
        Datum current = list;
        while(current.getType() == Datum_Type::D_Pair) {
            const auto pair = std::static_pointer_cast<PairDatum>(current.base);
            datum.push_back(pair->value.first);
            current = pair->value.second;
        }
        if(current.getType() != Datum_Type::D_NIL)
            throw SchemeException::Expander_Error(context + " must be a proper list");
        return datum;
    }
    // 取符号名
    std::string symbol_name(const Datum& datum) {
        return std::static_pointer_cast<SymbolDatum>(datum.base)->value;
    }
    // 判断名字是否在 literal 列表中
    bool is_literal(const std::string& name, const std::vector<std::string>& literals) {
        for(const std::string& literal : literals)
            if(literal == name) return true;
        return false;
    }
    // 模式变量绑定：repeated=true 表示 ellipsis 下的序列
    struct Binding {
        bool repeated;
        Datum datum;
        std::vector<Binding> items;
        explicit Binding(const Datum& value) : repeated(false), datum(value) {}
        explicit Binding(std::vector<Binding> values)
            : repeated(true), datum(NilAccessor::nil_datum()), items(std::move(values)) {}
    };
    using Bindings = std::unordered_map<std::string, Binding>;
    // 模式/模板列表拆分后的单个元素
    struct SequenceElement {
        Datum datum;
        bool repeated;
    };
    // 列表元素和尾部（dotted tail）
    struct Sequence {
        std::vector<SequenceElement> elements;
        Datum tail;
        Sequence(std::vector<SequenceElement> e, const Datum& t) : elements(std::move(e)), tail(t) {}
    };
    // 判断两个语法 datum 是否完全相同
    bool same_syntax(const Datum& a, const Datum& b) {
        if(a.getType() != b.getType()) return false;
        switch(a.getType()) {
        case Datum_Type::D_Pair: {
            const auto x = std::static_pointer_cast<PairDatum>(a.base);
            const auto y = std::static_pointer_cast<PairDatum>(b.base);
            return same_syntax(x->value.first, y->value.first) && same_syntax(x->value.second, y->value.second);
        }
        case Datum_Type::D_Integer:
            return std::static_pointer_cast<IntegerDatum>(a.base)->value == std::static_pointer_cast<IntegerDatum>(b.base)->value;
        case Datum_Type::D_Rational:
            return std::static_pointer_cast<RationalNumberDatum>(a.base)->value == std::static_pointer_cast<RationalNumberDatum>(b.base)->value;
        case Datum_Type::D_Boolean:
            return std::static_pointer_cast<BooleanDatum>(a.base)->value == std::static_pointer_cast<BooleanDatum>(b.base)->value;
        case Datum_Type::D_Character:
            return std::static_pointer_cast<CharacterDatum>(a.base)->value == std::static_pointer_cast<CharacterDatum>(b.base)->value;
        case Datum_Type::D_String:
            return std::static_pointer_cast<StringDatum>(a.base)->value == std::static_pointer_cast<StringDatum>(b.base)->value;
        case Datum_Type::D_Symbol:
            return std::static_pointer_cast<SymbolDatum>(a.base)->value == std::static_pointer_cast<SymbolDatum>(b.base)->value;
        case Datum_Type::D_NIL:
            return true;
        default:
            return a.base.get() == b.base.get();
        }
    }
    // 比较两个绑定树
    bool binding_equal(const Binding& a, const Binding& b) {
        if(a.repeated != b.repeated) return false;
        if(!a.repeated) return same_syntax(a.datum, b.datum);
        if(a.items.size() != b.items.size()) return false;
        for(std::size_t i=0; i<a.items.size(); i++)
            if(!binding_equal(a.items[i], b.items[i])) return false;
        return true;
    }
    // 收集模式中的模式变量（跳过 _、...、literal 和宏名）
    void collect_pattern_variables(const Datum& pattern, const std::vector<std::string>& literals,
                                   std::vector<std::string>& vars) {
        if(pattern.getType() == Datum_Type::D_Symbol) {
            const std::string name = symbol_name(pattern);
            if(name == "_" || name == "..." || is_literal(name, literals)) return;
            for(const std::string& var : vars)
                if(var == name) return;
            vars.push_back(name);
            return;
        }
        if(pattern.getType() == Datum_Type::D_Pair) {
            const auto pair = std::static_pointer_cast<PairDatum>(pattern.base);
            collect_pattern_variables(pair->value.first, literals, vars);
            collect_pattern_variables(pair->value.second, literals, vars);
        }
    }
    // 拆分输入列表为元素和尾部
    void split_input(const Datum& input, std::vector<Datum>& elements, Datum& tail) {
        Datum current = input;
        while(current.getType() == Datum_Type::D_Pair) {
            const auto pair = std::static_pointer_cast<PairDatum>(current.base);
            elements.push_back(pair->value.first);
            current = pair->value.second;
        }
        tail = current;
    }
    // 用元素和尾部重建列表
    Datum build_list_from(const std::vector<Datum>& elements, std::size_t start, const Datum& tail) {
        Datum result = tail;
        for(std::size_t i=elements.size(); i>start; i--)
            result = make_pair(elements[i-1], result);
        return result;
    }
    // 把模式/模板列表拆成元素并标记 ... 重复
    Sequence parse_sequence(const Datum& datum, const std::string& context) {
        std::vector<Datum> raw;
        Datum tail = NilAccessor::nil_datum();
        split_input(datum, raw, tail);
        std::vector<SequenceElement> elements;
        for(std::size_t i=0; i<raw.size(); i++) {
            if(is_symbol_name(raw[i], "...")) {
                if(elements.empty() || elements.back().repeated)
                    throw SchemeException::Expander_Error("invalid ellipsis in " + context);
                elements.back().repeated = true;
            } else {
                elements.push_back(SequenceElement{raw[i], false});
            }
        }
        return Sequence(std::move(elements), tail);
    }
    // 模式匹配入口
    bool match_pattern(const Datum& pattern, const Datum& input,
                       const std::vector<std::string>& literals, Bindings& bindings);
    // 递归匹配列表元素
    bool match_sequence(const std::vector<SequenceElement>& pattern_elements, std::size_t pi,
                        const std::vector<Datum>& input_elements, std::size_t ii,
                        const Datum& input_tail, const Datum& pattern_tail,
                        const std::vector<std::string>& literals, Bindings& bindings) {
        if(pi == pattern_elements.size()) {
            const Datum remaining = build_list_from(input_elements, ii, input_tail);
            return match_pattern(pattern_tail, remaining, literals, bindings);
        }
        const SequenceElement& elem = pattern_elements[pi];
        if(!elem.repeated) {
            if(ii >= input_elements.size()) return false;
            Bindings temp = bindings;
            if(!match_pattern(elem.datum, input_elements[ii], literals, temp)) return false;
            if(!match_sequence(pattern_elements, pi+1, input_elements, ii+1, input_tail,
                               pattern_tail, literals, temp)) return false;
            bindings = std::move(temp);
            return true;
        }
        // 重复元素：先收集它包含的模式变量
        std::vector<std::string> vars;
        collect_pattern_variables(elem.datum, literals, vars);
        const std::size_t max_count = input_elements.size() - ii;
        for(std::size_t count=0; count<=max_count; count++) {
            Bindings temp = bindings;
            std::vector<Bindings> parts;
            bool ok = true;
            for(std::size_t k=0; k<count; k++) {
                Bindings local;
                if(!match_pattern(elem.datum, input_elements[ii+k], literals, local)) {
                    ok = false;
                    break;
                }
                parts.push_back(std::move(local));
            }
            if(!ok) continue;
            for(const std::string& var : vars) {
                std::vector<Binding> seq;
                for(const Bindings& part : parts) {
                    const auto found = part.find(var);
                    if(found == part.end()) {
                        ok = false;
                        break;
                    }
                    seq.push_back(found->second);
                }
                if(!ok) break;
                temp.insert_or_assign(var, Binding(std::move(seq)));
            }
            if(!ok) continue;
            if(match_sequence(pattern_elements, pi+1, input_elements, ii+count, input_tail,
                              pattern_tail, literals, temp)) {
                bindings = std::move(temp);
                return true;
            }
        }
        return false;
    }
    // 匹配一个模式
    bool match_pattern_core(const Datum& pattern, const Datum& input,
                            const std::vector<std::string>& literals, Bindings& bindings) {
        if(pattern.getType() == Datum_Type::D_Symbol) {
            const std::string name = symbol_name(pattern);
            if(name == "_") return true;
            if(is_literal(name, literals)) {
                if(input.getType() != Datum_Type::D_Symbol) return false;
                return symbol_name(input) == name;
            }
            const auto found = bindings.find(name);
            if(found != bindings.end())
                return binding_equal(found->second, Binding(input));
            bindings.emplace(name, Binding(input));
            return true;
        }
        if(pattern.getType() == Datum_Type::D_NIL)
            return input.getType() == Datum_Type::D_NIL;
        if(pattern.getType() == Datum_Type::D_Pair) {
            const Sequence seq = parse_sequence(pattern, "pattern");
            std::vector<Datum> input_elements;
            Datum input_tail = NilAccessor::nil_datum();
            split_input(input, input_elements, input_tail);
            return match_sequence(seq.elements, 0, input_elements, 0, input_tail, seq.tail, literals, bindings);
        }
        return same_syntax(pattern, input);
    }
    // 匹配成功后才提交绑定
    bool match_pattern(const Datum& pattern, const Datum& input,
                       const std::vector<std::string>& literals, Bindings& bindings) {
        Bindings temp = bindings;
        if(!match_pattern_core(pattern, input, literals, temp)) return false;
        bindings = std::move(temp);
        return true;
    }
    // 收集模板中当前层真正重复的变量
    void collect_template_repeated_variables(const Datum& tpl, const Bindings& bindings,
                                             std::vector<std::string>& names) {
        if(tpl.getType() == Datum_Type::D_Symbol) {
            const std::string name = symbol_name(tpl);
            const auto found = bindings.find(name);
            if(found != bindings.end() && found->second.repeated) {
                for(const std::string& existing : names)
                    if(existing == name) return;
                names.push_back(name);
            }
            return;
        }
        if(tpl.getType() == Datum_Type::D_Pair) {
            const auto pair = std::static_pointer_cast<PairDatum>(tpl.base);
            collect_template_repeated_variables(pair->value.first, bindings, names);
            collect_template_repeated_variables(pair->value.second, bindings, names);
        }
    }
}

namespace Expander {
    // 模式 & 模板
    struct MacroRule {
        Datum pattern;
        Datum template_datum;
    };
    // 宏的字面量和规则
    struct Macro {
        std::vector<std::string> literals;
        std::vector<MacroRule> rules;
    };
    struct Expander::Impl {
        // Expander: design persistent macro, definition-section and hygiene state.
        Datum expand(const Datum& datum);
        Datum expand_let(const Datum& datum);
        Datum expand_letrec(const Datum& datum);
        Datum expand_cond(const Datum& datum);
        Datum expand_and(const Datum& datum);
        Datum expand_or(const Datum& datum);
        std::optional<Datum> expand_top_level(const Datum& datum);
        void define_macro(const Datum& datum);
        Datum expand_macro(const Datum& datum, const std::string& name);
        Datum instantiate_template(const Datum& tpl, const Bindings& bindings,
                                   std::unordered_map<std::string, std::string>& introduced);
        std::vector<Datum> instantiate_repeated_template(const Datum& tpl, const Bindings& bindings,
                                                         std::unordered_map<std::string, std::string>& introduced);
        bool is_template_reserved(const std::string& name) const;
        std::unordered_map<std::string, Macro> macros;
        std::unordered_map<std::string, std::string> aliases;
        bool definition_section = true;
        std::size_t temporary_counter = 0;
    };

    // let
    Datum Expander::Impl::expand_let(const Datum& datum) {
        // (let ((x init_x) (y init_y) ...) body1 body2 ...)
        const std::vector<Datum> items = list_datum(datum, "let");
        // items[0] -> let ; items[1] -> 绑定 ; items[2...] -> body
        if(items.size() < 3)
            throw SchemeException::Expander_Error("let expects bindings and a body");
        const std::vector<Datum> bindings = list_datum(items[1], "let bindings");
        std::vector<Datum> formals;
        std::vector<Datum> inits;
        for(const Datum& binding : bindings) {
            const std::vector<Datum> parts = list_datum(binding, "let binding");
            if(parts.size() != 2 || parts[0].getType() != Datum_Type::D_Symbol)
                throw SchemeException::Expander_Error("invalid let binding");
            formals.push_back(parts[0]);
            inits.push_back(expand(parts[1]));
        }
        // 构造lambda
        // (lambda (x y ...) body1 body2 ...)
        std::vector<Datum> lambda_items;
        lambda_items.push_back(make_symbol("lambda"));
        lambda_items.push_back(make_list(formals));
        for(std::size_t i=2; i<items.size(); i++)
            lambda_items.push_back(expand(items[i]));
        const Datum lambda_datum = make_list(lambda_items);
        // 构造调用
        // ((lambda部分) init-x init-y ...)
        std::vector<Datum> call_items;
        call_items.push_back(lambda_datum);
        for(const Datum& init : inits)
            call_items.push_back(init);
        return make_list(call_items);
    }

    // letrec
    Datum Expander::Impl::expand_letrec(const Datum& datum) {
        const std::vector<Datum> items = list_datum(datum, "letrec");
        // items[0] -> letrec ; items[1] = 绑定 ; items[2...] = body
        if(items.size() < 3)
            throw SchemeException::Expander_Error("letrec expects bindings and a body");
        const std::vector<Datum> bindings = list_datum(items[1], "letrec bindings");
        std::vector<Datum> let_bindings; // 用(name #f)先占位
        std::vector<Datum> set_expressions; // 再(set! name init)初始化
        for(const Datum& binding : bindings) {
            const std::vector<Datum> parts = list_datum(binding, "letrec binding");
            if(parts.size() != 2 || parts[0].getType() != Datum_Type::D_Symbol)
                throw SchemeException::Expander_Error("invalid letrec binding");
            // 占位绑定
            std::vector<Datum> placeholder;
            placeholder.push_back(parts[0]);
            placeholder.push_back(make_boolean(false));
            let_bindings.push_back(make_list(placeholder));

            // set!赋值
            std::vector<Datum> sets;
            sets.push_back(make_symbol("set!"));
            sets.push_back(parts[0]);
            sets.push_back(parts[1]);
            set_expressions.push_back(make_list(sets));
        }
        // 构造
        // (let ((name1 #f) (name2 #f)...)
        // (set! name1 init1) (set! name2 init2) ... body1 body2 ...)
        std::vector<Datum> let_items;
        let_items.push_back(make_symbol("let"));
        let_items.push_back(make_list(let_bindings));
        for(const Datum& expr : set_expressions)
            let_items.push_back(expr);
        for(std::size_t i=2; i<items.size(); i++)
            let_items.push_back(items[i]);
        return expand_let(make_list(let_items));
    }
    // cond
    Datum Expander::Impl::expand_cond(const Datum& datum) {
        // items[0] = cond ; items[1...] = 分支
        const std::vector<Datum> items = list_datum(datum, "cond");
        // 无分支 : (cond) -> (if #f #f)
        if(items.size() == 1) {
            std::vector<Datum> if_items;
            if_items.push_back(make_symbol("if"));
            if_items.push_back(make_boolean(false));
            if_items.push_back(make_boolean(false));
            return make_list(if_items);
        }
        const std::vector<Datum> clause = list_datum(items[1], "cond clause");
        if(clause.empty())
            throw SchemeException::Expander_Error("empty cond clause");
        // else分支
        if(is_symbol_name(clause[0], "else")) {
            if(items.size() != 2)
                throw SchemeException::Expander_Error("else must be the last cond clause");
            // else后要有>=1表达式
            if(clause.size() < 2) 
                throw SchemeException::Expander_Error("else requires at least one expression");
            // (cond (else e1 e2 ...)) -> (begin e1 e2 ...)
            std::vector<Datum> begin_items;
            begin_items.push_back(make_symbol("begin"));
            for(std::size_t i=1; i<clause.size(); i++)
                begin_items.push_back(expand(clause[i]));
            return make_list(begin_items);
        }
        // test-only分支:
        // (cond (test) rest...) -> (let ((tmp test)) (if tmp tmp (cond rest...)))
        if(clause.size() == 1) {
            const Datum test = expand(clause[0]);
            // 剩余分支
            std::vector<Datum> rest_items;
            rest_items.push_back(make_symbol("cond"));
            for(std::size_t i=2; i<items.size(); i++)
                rest_items.push_back(items[i]);
            const Datum alternative = expand_cond(make_list(rest_items));
            const std::string tmp_name = "#cond-tmp-" + std::to_string(temporary_counter++);
            const Datum tmp = make_symbol(tmp_name);
            // (tmp test)
            std::vector<Datum> binding;
            binding.push_back(tmp);
            binding.push_back(test);
            std::vector<Datum> bindings;
            bindings.push_back(make_list(binding));
            // (if tmp tmp alternative)
            std::vector<Datum> if_items;
            if_items.push_back(make_symbol("if"));
            if_items.push_back(tmp);
            if_items.push_back(tmp);
            if_items.push_back(alternative);
            // (let ((tmp test)) (if tmp tmp alternative))
            std::vector<Datum> let_items;
            let_items.push_back(make_symbol("let"));
            let_items.push_back(make_list(bindings));
            let_items.push_back(make_list(if_items));
            return expand_let(make_list(let_items));
        }
        // =>分支:
        // (cond (test => proc) rest...) -> (let ((tmp test)) (if tmp (proc tmp) (cond rest...)))
        if(clause.size() >= 2 && is_symbol_name(clause[1], "=>")) {
            if(clause.size() != 3)  
                throw SchemeException::Expander_Error("cond => clause expects test, =>, and receiver");
            const Datum test = expand(clause[0]);
            const Datum proc = expand(clause[2]);
            // 剩余分支
            std::vector<Datum> rest_items;
            rest_items.push_back(make_symbol("cond"));
            for(std::size_t i=2; i<items.size(); i++)
                rest_items.push_back(items[i]);
            const Datum alternative = expand_cond(make_list(rest_items));
            const std::string tmp_name = "#cond-tmp-" + std::to_string(temporary_counter++);
            const Datum tmp = make_symbol(tmp_name);
            // (tmp test)
            std::vector<Datum> binding;
            binding.push_back(tmp);
            binding.push_back(test);
            std::vector<Datum> bindings;
            bindings.push_back(make_list(binding));
            // (proc tmp)
            std::vector<Datum> call_items;
            call_items.push_back(proc);
            call_items.push_back(tmp);
            const Datum call = make_list(call_items);
            // (if tmp (proc tmp) alternative)
            std::vector<Datum> if_items;
            if_items.push_back(make_symbol("if"));
            if_items.push_back(tmp);
            if_items.push_back(call);
            if_items.push_back(alternative);
            // (let ((tmp test)) (if tmp (proc tmp) alternative))
            std::vector<Datum> let_items;
            let_items.push_back(make_symbol("let"));
            let_items.push_back(make_list(bindings));
            let_items.push_back(make_list(if_items));
            return expand_let(make_list(let_items));
        }

        // 普通分支: (test e1 e2 ...) -> (if test (begin e1 e2 ...) (cond 后续分支...))
        const Datum test = expand(clause[0]);
        std::vector<Datum> consequent_items;
        consequent_items.push_back(make_symbol("begin"));
        for(std::size_t i=1; i<clause.size(); i++)
            consequent_items.push_back(expand(clause[i]));
        const Datum consequent = make_list(consequent_items); // 当前分支的结果表达式
        // 剩余的重新构造cond
        std::vector<Datum> rest_items;
        rest_items.push_back(make_symbol("cond"));
        for(std::size_t i=2; i<items.size(); i++)
            rest_items.push_back(items[i]);
        const Datum alternative = expand_cond(make_list(rest_items));
        std::vector<Datum> if_items;
        if_items.push_back(make_symbol("if"));
        if_items.push_back(test);
        if_items.push_back(consequent);
        if_items.push_back(alternative);
        return make_list(if_items);
    }

    // and
    Datum Expander::Impl::expand_and(const Datum& datum) {
        // (and e1 e2 ...)
        const std::vector<Datum> items = list_datum(datum, "and");
        // (and) -> #t
        if(items.size() == 1) return make_boolean(true);
        // (and e) -> e
        if(items.size() == 2) return expand(items[1]);
        // (and e1 e2 ...) -> (if e1 (and e2 ...) #f)
        const Datum first = expand(items[1]);
        std::vector<Datum> rest_items;
        // 剩余分支
        rest_items.push_back(make_symbol("and"));
        for(std::size_t i=2; i<items.size(); i++)
            rest_items.push_back(items[i]);
        const Datum rest = expand_and(make_list(rest_items));
        // (if first rest #f)
        std::vector<Datum> if_items;
        if_items.push_back(make_symbol("if"));
        if_items.push_back(first);
        if_items.push_back(rest);
        if_items.push_back(make_boolean(false));
        return make_list(if_items);
    }

    // or
    Datum Expander::Impl::expand_or(const Datum& datum) {
        // (or e1 e2 ...)
        const std::vector<Datum> items = list_datum(datum, "or");
        // (or) -> #f
        if(items.size() == 1) return make_boolean(false);
        // (or e) -> e
        if(items.size() == 2) return expand(items[1]);
        // (or e1 e2 ...) -> (let ((tmp e1)) (if tmp tmp (or e2 ...)))
        const Datum first = expand(items[1]);
        std::vector<Datum> rest_items;
        rest_items.push_back(make_symbol("or"));
        for(std::size_t i=2; i<items.size(); i++)
            rest_items.push_back(items[i]);
        // 剩余分支
        const Datum rest = expand_or(make_list(rest_items));
        const std::string tmp_name = "#or-tmp-" + std::to_string(temporary_counter++);
        const Datum tmp = make_symbol(tmp_name);
        // (tmp first)
        std::vector<Datum> binding;
        binding.push_back(tmp);
        binding.push_back(first);
        std::vector<Datum> bindings;
        bindings.push_back(make_list(binding));
        // (if tmp tmp rest)
        std::vector<Datum> if_items;
        if_items.push_back(make_symbol("if"));
        if_items.push_back(tmp);
        if_items.push_back(tmp);
        if_items.push_back(rest);
        // (let ((tmp first)) (if tmp tmp rest))
        std::vector<Datum> let_items;
        let_items.push_back(make_symbol("let"));
        let_items.push_back(make_list(bindings));
        let_items.push_back(make_list(if_items));
        return expand_let(make_list(let_items));
    }

    // define-syntax：只保存规则，不产生普通表达式
    void Expander::Impl::define_macro(const Datum& datum) {
        const std::vector<Datum> items = list_datum(datum, "define-syntax");
        if(items.size() != 3)
            throw SchemeException::Expander_Error("define-syntax expects a name and syntax-rules");
        if(items[1].getType() != Datum_Type::D_Symbol)
            throw SchemeException::Expander_Error("define-syntax name must be a symbol");
        const std::string name = std::static_pointer_cast<SymbolDatum>(items[1].base)->value;
        const std::vector<Datum> syntax_rules = list_datum(items[2], "syntax-rules");
        if(syntax_rules.size() < 2 || !is_symbol_name(syntax_rules[0], "syntax-rules"))
            throw SchemeException::Expander_Error("define-syntax expects syntax-rules");
        // 字面标识符列表
        const std::vector<Datum> literal_items = list_datum(syntax_rules[1], "syntax-rules literals");
        Macro macro;
        for(const Datum& literal : literal_items) {
            if(literal.getType() != Datum_Type::D_Symbol)
                throw SchemeException::Expander_Error("syntax-rules literal must be a symbol");
            macro.literals.push_back(std::static_pointer_cast<SymbolDatum>(literal.base)->value);
        }
        // 规则列表
        for(std::size_t i=2; i<syntax_rules.size(); i++) {
            const std::vector<Datum> rule_items = list_datum(syntax_rules[i], "syntax-rules rule");
            if(rule_items.size() != 2)
                throw SchemeException::Expander_Error("syntax-rules rule expects pattern and template");
            macro.rules.push_back(MacroRule{rule_items[0], rule_items[1]});
        }
        macros[name] = macro;
    }
    // 顶层入口: 宏定义返回 nullopt
    // 普通表达的是正常进入展开即可
    std::optional<Datum> Expander::Impl::expand_top_level(const Datum& datum) {
        if(datum.getType() == Datum_Type::D_Pair) {
            const auto pair = std::static_pointer_cast<PairDatum>(datum.base);
            if(is_symbol_name(pair->value.first, "define-syntax")) {
                if(!definition_section)
                    throw SchemeException::Expander_Error("define-syntax must appear before expressions");
                define_macro(datum);
                return std::nullopt;
            }
        }
        definition_section = false;
        return expand(datum);
    }
    // 宏调用的模式匹配与模板实例化
    Datum Expander::Impl::expand_macro(const Datum& datum, const std::string& name) {
        const auto macro_found = macros.find(name);
        if(macro_found == macros.end())
            throw SchemeException::Expander_Error("unknown macro: " + name);
        const Macro& macro = macro_found->second;
        for(const MacroRule& rule : macro.rules) {
            std::vector<std::string> literals = macro.literals;
            literals.push_back(name);
            Bindings bindings;
            if(!match_pattern(rule.pattern, datum, literals, bindings)) continue;
            std::unordered_map<std::string, std::string> introduced;
            const Datum expanded = instantiate_template(rule.template_datum, bindings, introduced);
            return expand(expanded);
        }
        throw SchemeException::Expander_Error("no matching syntax-rules pattern: " + name);
    }
    // 模板中的保留名字不重命名
    bool Expander::Impl::is_template_reserved(const std::string& name) const {
        if(name == "quote" || name == "if" || name == "begin" || name == "define" ||
           name == "set!" || name == "lambda" || name == "let" || name == "letrec" ||
           name == "cond" || name == "and" || name == "or" || name == "else" ||
           name == "=>" || name == "..." || name == "_" || name == "define-syntax" ||
           name == "syntax-rules") return true;
        return macros.find(name) != macros.end();
    }
    // 展开模板中一个重复片段
    std::vector<Datum> Expander::Impl::instantiate_repeated_template(
        const Datum& tpl, const Bindings& bindings,
        std::unordered_map<std::string, std::string>& introduced) {
        std::vector<std::string> names;
        collect_template_repeated_variables(tpl, bindings, names);
        if(names.empty())
            throw SchemeException::Expander_Error("ellipsis template has no repeated pattern variable");
        const std::size_t count = bindings.find(names[0])->second.items.size();
        for(const std::string& name : names)
            if(bindings.find(name)->second.items.size() != count)
                throw SchemeException::Expander_Error("ellipsis variables have different lengths");
        std::vector<Datum> result;
        for(std::size_t i=0; i<count; i++) {
            Bindings row = bindings;
            for(const std::string& name : names) {
                auto found = row.find(name);
                found->second = found->second.items[i];
            }
            result.push_back(instantiate_template(tpl, row, introduced));
        }
        return result;
    }
    // 替换模板中的模式变量, 并给模板引入的标识符改名
    Datum Expander::Impl::instantiate_template(
        const Datum& tpl, const Bindings& bindings,
        std::unordered_map<std::string, std::string>& introduced) {
        if(tpl.getType() == Datum_Type::D_Symbol) {
            const std::string name = symbol_name(tpl);
            const auto bound = bindings.find(name);
            if(bound != bindings.end()) {
                if(bound->second.repeated)
                    throw SchemeException::Expander_Error("pattern variable used without ellipsis: " + name);
                return bound->second.datum;
            }
            if(is_template_reserved(name)) return tpl;
            const auto existing = introduced.find(name);
            if(existing != introduced.end()) return make_symbol(existing->second);
            const std::string internal = "#macro-" + std::to_string(temporary_counter++);
            introduced[name] = internal;
            aliases[internal] = name;
            return make_symbol(internal);
        }
        if(tpl.getType() != Datum_Type::D_Pair) return tpl;
        const Sequence seq = parse_sequence(tpl, "template");
        std::vector<Datum> result;
        for(const SequenceElement& elem : seq.elements) {
            if(!elem.repeated) {
                result.push_back(instantiate_template(elem.datum, bindings, introduced));
            } else {
                const std::vector<Datum> repeated = instantiate_repeated_template(elem.datum, bindings, introduced);
                result.insert(result.end(), repeated.begin(), repeated.end());
            }
        }
        const Datum tail = instantiate_template(seq.tail, bindings, introduced);
        return build_list_from(result, 0, tail);
    }

    Datum Expander::Impl::expand(const Datum& datum) {
        if(datum.getType() != Datum_Type::D_Pair) return datum;
        const std::vector<Datum> items = list_datum(datum, "expression");
        const Datum& head = items[0];
        // quote不展开
        if(is_symbol_name(head, "quote")) return datum;
        if(is_symbol_name(head, "define-syntax")) return datum;
        if(is_symbol_name(head, "let")) return expand_let(datum);
        if(is_symbol_name(head, "letrec")) return expand_letrec(datum);
        if(is_symbol_name(head, "cond")) return expand_cond(datum);
        if(is_symbol_name(head, "and")) return expand_and(datum);
        if(is_symbol_name(head, "or")) return expand_or(datum);
        if(head.getType() == Datum_Type::D_Symbol) {
            const std::string name = symbol_name(head);
            if(macros.find(name) != macros.end()) return expand_macro(datum, name);
        }
        // lambda只展开body
        if(is_symbol_name(head, "lambda") && items.size() >= 2) {
            std::vector<Datum> result;
            result.push_back(items[0]);
            result.push_back(items[1]);
            for(std::size_t i=2; i<items.size(); i++)
                result.push_back(expand(items[i]));
            return make_list(result);
        }
        // define对象不展开, 只展开值或函数体
        if(is_symbol_name(head, "define") && items.size() >= 2) {
            std::vector<Datum> result;
            result.push_back(items[0]);
            result.push_back(items[1]);
            for(std::size_t i=2; i<items.size(); i++)
                result.push_back(expand(items[i]));
            return make_list(result);
        }
        // set!目标不展开, 只展开值
        if(is_symbol_name(head, "set!") && items.size() >= 2) {
            std::vector<Datum> result;
            result.push_back(items[0]);
            result.push_back(items[1]);
            for(std::size_t i=2; i<items.size(); i++)
                result.push_back(expand(items[i]));
            return make_list(result);
        }
        std::vector<Datum> result;
        for(const Datum& item : items)
            result.push_back(expand(item)); // 递归
        return make_list(result);
    }

    Expander::Expander() : impl_(std::make_unique<Impl>()) {}
    Expander::~Expander() = default;
    Expander::Expander(Expander&&) noexcept = default;
    Expander& Expander::operator=(Expander&&) noexcept = default;

    std::optional<Datum_Utility::Datum>
    Expander::expand_top_level(const Datum_Utility::Datum& datum) {
        // Expander: use impl_ to expand one datum or record a macro definition.
        // Default pass-through lets core-only INTEGRATION tests run before Subtask 5.
        return impl_->expand_top_level(datum);
    }

    void Expander::register_aliases(Frame::CompileEnv& env) const
    {
        for(const auto& alias : impl_->aliases)
            env.add_alias(alias.first, alias.second);
    }
}
