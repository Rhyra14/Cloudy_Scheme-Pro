#include "Reader.h"
#include "Exception.h"

#include <stdexcept>
#include <numeric> // gcd
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace Lexer {
    // 判断是不是合法token
    // 这里不考虑delimiter
    bool validSymbol(const std::string& symbol)
    {
        // Reader: Which ordinary and peculiar identifiers are valid?
        if(symbol.empty()) return false;
        if(symbol == "+" || symbol == "-" || symbol == "...") return true;
        
        if(!CharSets::is_initial(symbol[0])) return false;
        for(size_t i=1; i<symbol.size(); i++) {
            const char ch = symbol[i];
            if(!CharSets::is_initial(ch) && !CharSets::is_digit(ch) && !CharSets::is_special_subsequent(ch))
                return false;
        }
        return true;
    }
    

    // '0' ~ '9'
    bool CharSets::is_digit(char ch)
    {
        // Reader: Which characters are ASCII decimal digits?
        return ch >= '0' && ch <= '9';
    }
    // hex number
    bool CharSets::is_hex_digit(char ch)
    {
        // Reader: Which characters are hexadecimal digits?
        return is_digit(ch) || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F');
    }

    bool CharSets::is_initial(char ch)
    {
        // Reader: Which characters may begin an identifier?
        if((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z')) return true;
        switch (ch) {
            case '!' : case '$' : case '%' : case '&' :
            case '*' : case '/' : case ':' : case '<' :
            case '=' : case '>' : case '?' : case '^' :
            case '_' : case '~' :
                return true;
            default :
                return false;
        } // 此处暂时不处理特殊的 +, -
    }

    bool CharSets::is_special_subsequent(char ch)
    {
        // Reader: Which punctuation may follow an identifier's first character?
        return (ch == '+') || (ch == '-') || (ch == '.') || (ch == '@');
    }

    //  是否为特殊单字符标识符
    bool CharSets::is_peculiar_identifier(char ch)
    {
        // Reader: Which single special characters are identifiers?
        return (ch == '+') || (ch == '-');
    }

    // 是否为token分隔符
    bool CharSets::is_delimiter(char ch)
    {
        // Reader: Which whitespace and punctuation characters delimit tokens?
        switch (ch) {
            case ' ' : case '\t' : case '\r' :
            case '\n' : case '\v' : case '\f' :
            case '(': case ')' : case '"' :
            case ';' : case '\'' : 
                return true;
            default :
                return false;
        }
    }

    bool digit_check(size_t radix, char ch)
    {
        // Reader: How should a digit be checked against the selected radix?
        switch (radix) {
            case 2 : return ch == '0' || ch == '1';
            case 8 : return ch >= '0' && ch <= '7';
            case 10 : return CharSets::is_digit(ch);
            case 16 : return CharSets::is_hex_digit(ch);
            default : return false; 
        }
    }

    int digit_value(char ch) {
        if(ch >= '0' && ch <= '9') return (ch - '0');
        if(ch >= 'a' && ch <= 'f') return (ch - 'a') + 10;
        if(ch >= 'A' && ch <= 'F') return (ch - 'A') + 10;
        return -1;  
    }

    constexpr long long INF = 2147483648LL;

    std::optional<std::variant<int, std::pair<int, int>>>
    validNumber(const std::string& number) // 判断数字的合法性(包括有理数) 并返回数字
    {
        // Reader: How should integers and exact rational numbers be distinguished?
        if(number.empty()) return std::nullopt;
        
        size_t pos = 0;
        size_t radix = 10;

        if(number[pos] == '#') {
            if(pos + 1 >= number.size()) return std::nullopt;
            const char r = number[pos + 1];
            if(r == 'b') radix = 2;
            else if(r == 'o') radix = 8;
            else if(r == 'd') radix = 10;
            else if(r == 'x') radix = 16;
            else return std::nullopt;
            pos += 2;
        }

        bool negative = false;
        if(pos < number.size() && (number[pos] == '+' || number[pos] == '-')) {
            negative = (number[pos] == '-');
            pos ++;
        }

        long long numerator = 0;
        size_t digit = 0;
        while(pos < number.size() && number[pos] != '/') {
            const char ch = number[pos];
            if(!digit_check(radix, ch)) return std::nullopt;
            numerator = numerator * static_cast<long long>(radix) + digit_value(ch);
            if(numerator > INF) return std::nullopt;
            pos ++;
            digit ++;
        }
        if(digit == 0) return std::nullopt;
        
        if(pos < number.size()) {
            pos ++; // 说明是有理数
            long long denominator = 0;
            size_t digit = 0;
            while(pos < number.size()) {
                const char ch = number[pos];
                if(!digit_check(radix, ch)) return std::nullopt;
                denominator = denominator * static_cast<long long>(radix) + digit_value(ch);
                if(denominator >= INF) return std::nullopt;
                // denominator 不能取 inf
                pos ++;
                digit ++;
            }
            if(digit == 0 || denominator == 0) return std::nullopt;

            if(!negative && numerator == INF) return std::nullopt;
            if(negative) numerator = -numerator;
            const long long g = std::gcd(numerator, denominator);
            numerator /= g;
            denominator /= g;
            if(denominator == 1) return std::variant<int, std::pair<int, int>>(static_cast<int>(numerator));
            else return std::variant<int, std::pair<int, int>>(std::make_pair(static_cast<int>(numerator), static_cast<int>(denominator))); 
        }

        if(!negative && numerator == INF) return std::nullopt;
        if(negative) numerator = -numerator;
        return std::variant<int, std::pair<int, int>>(static_cast<int>(numerator));
    }
}

namespace Reader {
    CharStream::CharStream(std::istream& input) : in_(input) {}

    int CharStream::peek() const
    {
        return in_.peek();
    }

    int CharStream::get()
    {
        const int character = in_.get();
        if (character == '\n') ++line_;
        return character;
    }

    namespace {
        using namespace Datum_Utility;

        // 跳过空白符 & ';'注释
        void skip(CharStream& in) {
            for(; ;) {
                const int c = in.peek();
                if(c == -1) return ;
                if(c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f') {
                    in.get();
                } else if(c == ';') {
                    while(in.peek() != -1 && in.get() != '\n') {}
                } else return ;
            }
        }

        // 读一个token, 直到delimiter or EOF
        std::string read_token(CharStream& in) {
            std::string token = "";
            while(in.peek() != -1) {
                const int next = in.peek();
                if(Lexer::CharSets::is_delimiter(static_cast<char>(next))) break ;
                token.push_back(static_cast<char>(in.get()));
            }
            return token;
        }

        // 把 validNumber 的结果包装成Datum类型
        // 即 int -> integerDatum ; pair<int, int> -> RationalNumebrDatum
        Datum make_number(const std::variant<int, std::pair<int, int>>& number) {
            if(const auto* n = std::get_if<int>(&number))
                return Datum(std::make_shared<IntegerDatum>(*n));
            return Datum(std::make_shared<RationalNumberDatum>(std::get<std::pair<int, int>>(number)));
        }

        // 读字符串字面量, 以StringDatum输出
        Datum read_string(CharStream& in) {
            in.get(); // 消费'"'
            std::string text = "";
            for(; ;) {
                const int c = in.get();
                if(c == -1)
                    throw SchemeException::Reader_Error("unterminated string");
                if(c == '"') break ;

                if(c == '\\') {
                    const int e = in.get();
                    if(e == -1)
                        throw SchemeException::Reader_Error("escape at EOF");
                    switch(e) {
                        case 'n' : text.push_back('\n'); break ;
                        case 't' : text.push_back('\t'); break ;
                        case '\\' : text.push_back('\\'); break ;
                        case '"' : text.push_back('"'); break ;
                        default :
                            throw SchemeException::Reader_Error("invalid escape");
                    }
                } else {
                    text.push_back(static_cast<char>(c));
                }
            }
            return Datum(std::make_shared<StringDatum>(text));
        }

        // 读'#'开头字符
        Datum read_char(CharStream& in) {
            in.get(); // 消费'#'
            const int c = in.peek();
            if(c == -1) 
                throw SchemeException::Reader_Error("incomplete literal of '#'");
        
            const char ch = static_cast<char>(c);
            if(ch == 't' || ch == 'f') {
                in.get();
                const int next = in.peek();
                if(next != -1 && !Lexer::CharSets::is_delimiter(static_cast<char>(next)))
                    throw SchemeException::Reader_Error("invalid boolean literal");
                return Datum(std::make_shared<BooleanDatum>(ch == 't'));
            }

            if(ch == '\\') {
                in.get();
                const int c = in.get();
                if(c == -1)
                    throw SchemeException::Reader_Error("incomplete character literal");
                return Datum(std::make_shared<CharacterDatum>(static_cast<char>(c)));
            }

            if(ch == 'b' || ch == 'o' || ch == 'd' || ch == 'x') {
                const std::string token = "#" + read_token(in);
                const auto number = Lexer::validNumber(token);
                if(!number)
                    throw SchemeException::Reader_Error("invalid number: " + token);
                return make_number(*number);
            }

            throw SchemeException::Reader_Error("invalid literal of '#'");
        }

        // 把列表变成Pair链
        Datum make_list(const std::vector<Datum>& datum, Datum tail) {
            Datum result = std::move(tail);
            // 倒序加Pair
            for(auto it = datum.rbegin(); it != datum.rend(); ++it) {
                result = Datum(std::make_shared<PairDatum>(std::make_pair(*it, result)));
            }
            return result;
        }

        // 读列表
        // 相当于括号匹配
        Datum read_list(CharStream& in) {
            in.get();
            std::vector<Datum> datum;
            for(; ;) {
                skip(in);
                const int next = in.peek();
                if(next == -1)
                    throw SchemeException::Reader_Error("unterminated list");
                
                if(next == ')') {
                    in.get();
                    return make_list(datum, NilAccessor::nil_datum());
                }

                if(next == '.') {
                    const std::string token = read_token(in);
                    if(token == ".") {
                        if(datum.empty())
                            throw SchemeException::Reader_Error("dot without preceding element");
                        skip(in);
                        if(in.peek() == -1 || in.peek() == ')')
                            throw SchemeException::Reader_Error("dot without following datum");
                        
                        Datum tail = read_datum(in);
                        skip(in);
                        if(in.peek() != ')')
                            throw SchemeException::Reader_Error("expected ')' after dotted tail");
                        in.get();
                        return make_list(datum, tail);
                    }

                    if(Lexer::validSymbol(token)) {
                        datum.push_back(Datum(std::make_shared<SymbolDatum>(token)));
                        continue ;
                    }

                    throw SchemeException::Reader_Error("invalid token: " + token);
                }

                datum.push_back(read_datum(in));
            }
        }
    }

    Datum read_datum(CharStream& in)
    {
        // Reader: How should atoms, lists, comments, and abbreviations be read?
        skip(in);
        const int c = in.peek();
        if(c == -1)
            throw SchemeException::Reader_Error("unexpected end of input");
        
        switch (c) {
            case '(' : return read_list(in);
            case ')' : throw SchemeException::Reader_Error("unexpected ')'");
            case '"' : return read_string(in);
            case '#' : return read_char(in);
            case '\'' : { // quote的改写
                in.get();
                std::vector<Datum> datum;
                datum.push_back(Datum(std::make_shared<SymbolDatum>("quote")));
                datum.push_back(read_datum(in));
                return make_list(datum, NilAccessor::nil_datum());
            }
            default : { // 普通数字 or 标识符
                const std::string token = read_token(in);
                if(const auto number = Lexer::validNumber(token))
                    return make_number(*number);
                if(Lexer::validSymbol(token))
                    return Datum(std::make_shared<SymbolDatum>(token));

                throw SchemeException::Reader_Error("invalid token: " + token);
            }
        }
    }
}
