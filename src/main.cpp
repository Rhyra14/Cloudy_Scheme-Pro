#include "Reader.h"
#include "Analyzer.h"
#include "Evaluator.h"
#include "Expander.h"

#include <iostream>
#include <cctype>

#ifdef _WIN32
#include <io.h> // _isatty, _fileno
#else
#include <unistd.h> // isatty, fileno
#endif

namespace {
    bool skip(Reader::CharStream& input) {
        while(input.peek() != -1) {
            const int ch = input.peek();
            if(std::isspace(static_cast<unsigned char>(ch))) input.get();
            else if(ch == ';') {while(input.peek() != -1 && input.get() != '\n') {}}
            else return true;
        }
        return false; // EOF or 只剩空白或注释
    }
}

int main() {
    // main interactive loop: connect Reader, Analyzer and Evaluation.
    // After Subtask 5, expand each datum before analysis.
    // bonus A
    Frame::CompileEnv compile_env;
    const std::shared_ptr<Frame::Env> environment = Evaluator::make_global_environment(compile_env);
    Reader::CharStream input(std::cin);

#ifdef _WIN32
    const bool interactive = _isatty(_fileno(stdin)) != 0;
#else
    const bool interactive = isatty(fileno(stdin)) != 0;
#endif

    Expander::Expander expander;

    while(1) {
        if(interactive) std::cout << "scheme> " << std::flush;
        try {
            if(!skip(input)) break;
            const Datum_Utility::Datum source = Reader::read_datum(input);
            const auto expanded = expander.expand_top_level(source);
            if(!expanded) continue ;
            expander.register_aliases(compile_env);
            const auto ast = Analyzer::analyze(*expanded, compile_env);
            const Datum_Utility::Datum value = Evaluator::evaluate(*ast.get(), *environment, true);
            if(value.getType() != Datum_Utility::Datum_Type::D_Void) {
                value.base->write(std::cout);
                std::cout << '\n';
            }
        } catch (const std::exception& error) {std::cerr << error.what() << '\n';}
    }
    return 0;
}
