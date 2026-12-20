#ifndef SCHEME_PRO_FRAME_H
#define SCHEME_PRO_FRAME_H

#include "Datum.h"

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Frame {
    // 编译期环境: Analyzer 做名字解析
    // mark (depth, index), 不存Datum
    struct CompileEnv {
        CompileEnv* parent;
        std::vector<std::string> local_vars;
        std::unordered_map<std::string, std::string> introduced_aliases;

        CompileEnv();
        CompileEnv(CompileEnv*, const std::vector<std::string>&);
        std::pair<int, int> resolve(const std::string&) const;
        std::pair<int, int> add(const std::string&);
        void remove_last();
        bool is_global() const;
        void add_alias(const std::string&, const std::string&);
    };

    struct Env : std::enable_shared_from_this<Env> {
        // Evaluation: design the runtime environment's storage.
        std::shared_ptr<Env> parent; // 外层环境
        std::vector<Datum_Utility::Datum> values; // 当前层的值

        explicit Env(std::shared_ptr<Env> = {});
        Datum_Utility::Datum get(int depth, int index) const;
        void set(int depth, int index, Datum_Utility::Datum);
        void add(Datum_Utility::Datum);
    };
}

#endif
