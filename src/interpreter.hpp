#include "parser.hpp"


// ==========================================
// 4. INTERPRETER / EVALUATOR
// ==========================================

struct JSFunc;
struct JSObject;
struct JSValue;
using NativeFunc = std::function<JSValue(const std::vector<JSValue>&)>;

// JSValue is a tagged union over JS's runtime types. It's a struct deriving from
// std::variant (rather than a plain `using` alias) specifically so it can be
// forward-declared above -- NativeFunc and JSObject both need to refer to JSValue
// before it's complete (function signatures / shared_ptr<vector<JSValue>>), which
// a bare alias can't support.
struct JSValue : std::variant<double, std::string, bool, std::nullptr_t,
                               std::shared_ptr<JSFunc>, std::shared_ptr<JSObject>,
                               std::shared_ptr<std::vector<JSValue>>, NativeFunc> {
    using variant::variant;
};

struct JSFunc {
    std::vector<std::string> params;
    std::shared_ptr<Node> body;
    std::shared_ptr<struct Env> closureEnv;
    bool isArrow = false; // arrow functions don't get their own `this`/`arguments` bindings
};

// Insertion-ordered object (JS objects preserve insertion order for string keys).
// A side index gives O(1) average lookup/update while `props` keeps iteration order
// for things like for-in and Object.keys/values.
struct JSObject {
    std::vector<std::pair<std::string, JSValue>> props;
    std::unordered_map<std::string, size_t> index;

    JSValue* find(const std::string& k) {
        auto it = index.find(k);
        if (it == index.end()) return nullptr;
        return &props[it->second].second;
    }
    void set(const std::string& k, JSValue v) {
        auto it = index.find(k);
        if (it != index.end()) { props[it->second].second = std::move(v); return; }
        index[k] = props.size();
        props.push_back({k, std::move(v)});
    }
};

struct Env {
    std::unordered_map<std::string, JSValue> vars;
    std::shared_ptr<Env> parent;
};

struct ReturnException { JSValue value; };
struct BreakException {};
struct ContinueException {};
struct ThrowException { JSValue value; }; // for JS-level `throw`, catchable by `try/catch`

bool isTruthy(const JSValue& v) {
    if (std::holds_alternative<bool>(v)) return std::get<bool>(v);
    if (std::holds_alternative<double>(v)) return std::get<double>(v) != 0;
    if (std::holds_alternative<std::string>(v)) return !std::get<std::string>(v).empty();
    if (std::holds_alternative<std::nullptr_t>(v)) return false;
    return true; // objects, arrays, functions are truthy
}

// Helper to format values for console.log and JSON.stringify
std::string valueToString(const JSValue& v, bool inJSON) {
    if (std::holds_alternative<double>(v)) {
        double d = std::get<double>(v);
        std::ostringstream oss;
        if (d == (long long)d) oss << (long long)d; else oss << d;
        return oss.str();
    }
    if (std::holds_alternative<std::string>(v)) {
        if (inJSON) {
            std::string s = "\"";
            for (char c : std::get<std::string>(v)) {
                if (c == '"') s += "\\\""; else if (c == '\\') s += "\\\\";
                else if (c == '\n') s += "\\n"; else if (c == '\r') s += "\\r";
                else if (c == '\t') s += "\\t"; else s += c;
            }
            return s + "\"";
        }
        return std::get<std::string>(v);
    }
    if (std::holds_alternative<bool>(v)) return std::get<bool>(v) ? "true" : "false";
    if (std::holds_alternative<std::nullptr_t>(v)) return "null";

    if (std::holds_alternative<std::shared_ptr<JSObject>>(v)) {
        auto obj = std::get<std::shared_ptr<JSObject>>(v);
        std::string res = inJSON ? "{" : "{ ";
        bool first = true;
        for (auto& [k, val] : obj->props) {
            if (!first) res += inJSON ? "," : ", ";
            res += (inJSON ? "\"" + k + "\":" : k + ": ") + valueToString(val, inJSON);
            first = false;
        }
        return res + (inJSON ? "}" : (obj->props.empty() ? "}" : " }"));
    }
    if (std::holds_alternative<std::shared_ptr<std::vector<JSValue>>>(v)) {
        auto arr = std::get<std::shared_ptr<std::vector<JSValue>>>(v);
        std::string res = inJSON ? "[" : "[ ";
        for (size_t i = 0; i < arr->size(); ++i) {
            if (i > 0) res += inJSON ? "," : ", ";
            res += valueToString((*arr)[i], inJSON);
        }
        return res + (inJSON ? "]" : (arr->empty() ? "]" : " ]"));
    }
    return "[function]";
}

// Reference-identity equality for heap types; value equality for primitives.
bool strictEquals(const JSValue& a, const JSValue& b) {
    if (a.index() != b.index()) {
        // allow null == undefined-ish (we only have one null type, so nothing to do)
        return false;
    }
    if (std::holds_alternative<double>(a)) return std::get<double>(a) == std::get<double>(b);
    if (std::holds_alternative<std::string>(a)) return std::get<std::string>(a) == std::get<std::string>(b);
    if (std::holds_alternative<bool>(a)) return std::get<bool>(a) == std::get<bool>(b);
    if (std::holds_alternative<std::nullptr_t>(a)) return true;
    if (std::holds_alternative<std::shared_ptr<JSObject>>(a))
        return std::get<std::shared_ptr<JSObject>>(a) == std::get<std::shared_ptr<JSObject>>(b);
    if (std::holds_alternative<std::shared_ptr<std::vector<JSValue>>>(a))
        return std::get<std::shared_ptr<std::vector<JSValue>>>(a) == std::get<std::shared_ptr<std::vector<JSValue>>>(b);
    if (std::holds_alternative<std::shared_ptr<JSFunc>>(a))
        return std::get<std::shared_ptr<JSFunc>>(a) == std::get<std::shared_ptr<JSFunc>>(b);
    return false; // NativeFunc: no identity comparison available
}

// JS's ToInt32 abstract operation (simplified: NaN/Infinity map to 0, otherwise wrap into
// the 32-bit signed range). Used by the bitwise/shift operators, which in JS always operate
// on 32-bit integers regardless of the double storage.
int32_t toInt32(double d) {
    if (!std::isfinite(d)) return 0;
    double t = std::trunc(d);
    double wrapped = std::fmod(t, 4294967296.0); // 2^32
    if (wrapped < 0) wrapped += 4294967296.0;
    uint32_t u = (uint32_t)wrapped;
    return (int32_t)u;
}

std::string typeOfValue(const JSValue& v) {
    if (std::holds_alternative<double>(v)) return "number";
    if (std::holds_alternative<std::string>(v)) return "string";
    if (std::holds_alternative<bool>(v)) return "boolean";
    if (std::holds_alternative<std::nullptr_t>(v)) return "object"; // matches real JS's `typeof null === "object"` quirk
    if (std::holds_alternative<std::shared_ptr<JSFunc>>(v) || std::holds_alternative<NativeFunc>(v)) return "function";
    return "object"; // JSObject, array
}

JSValue applyBinOp(const std::string& op, const JSValue& left, const JSValue& right) {
    if (std::holds_alternative<double>(left) && std::holds_alternative<double>(right)) {
        double l = std::get<double>(left), r = std::get<double>(right);
        if (op == "+") return l + r; if (op == "-") return l - r;
        if (op == "*") return l * r; if (op == "/") return l / r;
        if (op == "%") return std::fmod(l, r);
        if (op == "**") return std::pow(l, r);
        if (op == "&") return (double)(toInt32(l) & toInt32(r));
        if (op == "|") return (double)(toInt32(l) | toInt32(r));
        if (op == "^") return (double)(toInt32(l) ^ toInt32(r));
        if (op == "<<") return (double)(toInt32(l) << (toInt32(r) & 31));
        if (op == ">>") return (double)(toInt32(l) >> (toInt32(r) & 31));
        if (op == "==") return l == r; if (op == "!=") return l != r;
        if (op == "<") return l < r; if (op == ">") return l > r;
        if (op == "<=") return l <= r; if (op == ">=") return l >= r;
    } else if (std::holds_alternative<std::string>(left) && std::holds_alternative<std::string>(right)) {
        if (op == "+") return std::get<std::string>(left) + std::get<std::string>(right);
        if (op == "==") return std::get<std::string>(left) == std::get<std::string>(right);
        if (op == "!=") return std::get<std::string>(left) != std::get<std::string>(right);
        if (op == "<") return std::get<std::string>(left) < std::get<std::string>(right);
        if (op == ">") return std::get<std::string>(left) > std::get<std::string>(right);
        if (op == "<=") return std::get<std::string>(left) <= std::get<std::string>(right);
        if (op == ">=") return std::get<std::string>(left) >= std::get<std::string>(right);
    } else if (op == "+" && (std::holds_alternative<std::string>(left) || std::holds_alternative<std::string>(right))) {
        return valueToString(left, false) + valueToString(right, false);
    }
    if (op == "==") return strictEquals(left, right);
    if (op == "!=") return !strictEquals(left, right);
    throw std::runtime_error("Invalid binary operation: " + op);
}

// Minimal zero-dependency JSON parser
struct JSONParser {
    std::string src; size_t pos = 0;
    void skip() { while (pos < src.size() && isspace((unsigned char)src[pos])) pos++; }

    JSValue parseValue() {
        skip();
        if (pos >= src.size()) throw std::runtime_error("Unexpected end of JSON");
        char c = src[pos];
        if (c == '"') return parseString();
        if (c == '{') return parseObject();
        if (c == '[') return parseArray();
        if (c == 't' || c == 'f') return parseBool();
        if (c == 'n') return parseNull();
        if (c == '-' || isdigit((unsigned char)c)) return parseNumber();
        throw std::runtime_error("Invalid JSON");
    }
    JSValue parseString() {
        pos++; std::string res;
        while (pos < src.size() && src[pos] != '"') {
            if (src[pos] == '\\') {
                pos++; char esc = src[pos];
                if (esc == '"') res += '"'; else if (esc == '\\') res += '\\';
                else if (esc == 'n') res += '\n'; else if (esc == 't') res += '\t';
                else res += esc;
            } else res += src[pos];
            pos++;
        }
        if (pos < src.size()) pos++;
        return res;
    }
    JSValue parseNumber() {
        size_t start = pos;
        if (src[pos] == '-') pos++;
        while (pos < src.size() && isdigit((unsigned char)src[pos])) pos++;
        if (pos < src.size() && src[pos] == '.') { pos++; while (pos < src.size() && isdigit((unsigned char)src[pos])) pos++; }
        return std::stod(src.substr(start, pos - start));
    }
    JSValue parseBool() {
        if (src.substr(pos, 4) == "true") { pos += 4; return true; }
        if (src.substr(pos, 5) == "false") { pos += 5; return false; }
        throw std::runtime_error("Invalid JSON bool");
    }
    JSValue parseNull() {
        if (src.substr(pos, 4) == "null") { pos += 4; return nullptr; }
        throw std::runtime_error("Invalid JSON null");
    }
    JSValue parseObject() {
        pos++; auto obj = std::make_shared<JSObject>(); skip();
        if (src[pos] == '}') { pos++; return obj; }
        while (true) {
            skip(); if (src[pos] != '"') throw std::runtime_error("Expected string key");
            std::string key = std::get<std::string>(parseString());
            skip(); if (src[pos] != ':') throw std::runtime_error("Expected :"); pos++;
            obj->set(key, parseValue()); skip();
            if (src[pos] == ',') { pos++; continue; }
            if (src[pos] == '}') { pos++; break; }
            throw std::runtime_error("Expected , or }");
        }
        return obj;
    }
    JSValue parseArray() {
        pos++; auto arr = std::make_shared<std::vector<JSValue>>(); skip();
        if (src[pos] == ']') { pos++; return arr; }
        while (true) {
            arr->push_back(parseValue()); skip();
            if (src[pos] == ',') { pos++; continue; }
            if (src[pos] == ']') { pos++; break; }
            throw std::runtime_error("Expected , or ]");
        }
        return arr;
    }
};

class Interpreter {
public:
    std::shared_ptr<Env> globalEnv;

    Interpreter() { globalEnv = std::make_shared<Env>(); }

    JSValue* lookupRef(const std::string& name, std::shared_ptr<Env> env) {
        auto curr = env;
        while (curr) {
            auto it = curr->vars.find(name);
            if (it != curr->vars.end()) return &it->second;
            curr = curr->parent;
        }
        return nullptr;
    }

    // Invokes any callable JSValue (used by CallNode and by native array/string methods
    // that need to call back into user-defined functions, e.g. Array.map).
    JSValue callValue(const JSValue& callee, std::vector<JSValue> args, JSValue thisVal = nullptr) {
        if (std::holds_alternative<NativeFunc>(callee)) return std::get<NativeFunc>(callee)(args);
        if (std::holds_alternative<std::shared_ptr<JSFunc>>(callee)) {
            auto func = std::get<std::shared_ptr<JSFunc>>(callee);
            auto funcEnv = std::make_shared<Env>(); funcEnv->parent = func->closureEnv;
            if (!func->isArrow) {
                // Arrow functions have no `this` or `arguments` of their own -- they resolve
                // both lexically through the closure chain, so we deliberately don't bind them
                // here and let lookupRef fall through to the enclosing (non-arrow) function.
                funcEnv->vars["this"] = thisVal;
                funcEnv->vars["arguments"] = std::make_shared<std::vector<JSValue>>(args);
            }
            for (size_t i = 0; i < func->params.size(); ++i)
                funcEnv->vars[func->params[i]] = (i < args.size()) ? args[i] : JSValue(nullptr);
            try { eval(*func->body, funcEnv); } catch (ReturnException& e) { return e.value; }
            return nullptr;
        }
        throw std::runtime_error("Not a function");
    }

    void writeLValue(const Node* target, JSValue val, std::shared_ptr<Env> env) {
        if (auto id = dynamic_cast<const IdentNode*>(target)) {
            if (auto* ref = lookupRef(id->name, env)) { *ref = std::move(val); return; }
            env->vars[id->name] = std::move(val); return;
        }
        if (auto mem = dynamic_cast<const MemberNode*>(target)) {
            auto obj = eval(*mem->obj, env);
            if (std::holds_alternative<std::shared_ptr<JSObject>>(obj)) {
                std::get<std::shared_ptr<JSObject>>(obj)->set(mem->prop, std::move(val)); return;
            }
            throw std::runtime_error("Cannot assign to property of non-object");
        }
        if (auto idx = dynamic_cast<const IndexNode*>(target)) {
            auto obj = eval(*idx->obj, env); auto keyVal = eval(*idx->index, env);
            std::string key = valueToString(keyVal, false);
            if (std::holds_alternative<std::shared_ptr<JSObject>>(obj)) {
                std::get<std::shared_ptr<JSObject>>(obj)->set(key, std::move(val)); return;
            }
            if (std::holds_alternative<std::shared_ptr<std::vector<JSValue>>>(obj)) {
                auto arr = std::get<std::shared_ptr<std::vector<JSValue>>>(obj);
                try {
                    size_t i = std::stoul(key);
                    if (i >= arr->size()) arr->resize(i + 1, JSValue(nullptr));
                    (*arr)[i] = std::move(val);
                    return;
                } catch (...) {}
            }
            throw std::runtime_error("Cannot assign to index of non-object/array");
        }
        throw std::runtime_error("Invalid assignment target");
    }

    JSValue eval(const Node& node, std::shared_ptr<Env> env) {
        if (auto n = dynamic_cast<const NumNode*>(&node)) return n->val;
        if (auto n = dynamic_cast<const StrNode*>(&node)) return n->val;
        if (auto n = dynamic_cast<const BoolNode*>(&node)) return n->val;
        if (dynamic_cast<const NullNode*>(&node)) return nullptr;
        if (dynamic_cast<const ThisNode*>(&node)) {
            if (auto* ref = lookupRef("this", env)) return *ref;
            return nullptr;
        }

        if (auto n = dynamic_cast<const IdentNode*>(&node)) {
            if (auto* ref = lookupRef(n->name, env)) return *ref;
            throw std::runtime_error("Undefined variable: " + n->name);
        }

        if (auto n = dynamic_cast<const UnaryNode*>(&node)) {
            if (n->op == "typeof") {
                // typeof on an undeclared identifier returns "undefined" rather than throwing
                // (real JS ReferenceError-free behavior) -- everything else evaluates normally.
                if (auto id = dynamic_cast<const IdentNode*>(n->operand.get())) {
                    if (auto* ref = lookupRef(id->name, env)) return typeOfValue(*ref);
                    return std::string("undefined");
                }
                return typeOfValue(eval(*n->operand, env));
            }
            JSValue v = eval(*n->operand, env);
            if (n->op == "!") return !isTruthy(v);
            if (n->op == "-") {
                if (!std::holds_alternative<double>(v)) throw std::runtime_error("Unary '-' requires a number");
                return -std::get<double>(v);
            }
            if (n->op == "~") {
                if (!std::holds_alternative<double>(v)) throw std::runtime_error("Unary '~' requires a number");
                return (double)(~toInt32(std::get<double>(v)));
            }
            throw std::runtime_error("Unknown unary operator: " + n->op);
        }

        if (auto n = dynamic_cast<const UpdateNode*>(&node)) {
            JSValue cur = eval(*n->target, env);
            if (!std::holds_alternative<double>(cur)) throw std::runtime_error("'" + n->op + "' requires a number");
            double oldVal = std::get<double>(cur);
            double newVal = oldVal + (n->op == "++" ? 1 : -1);
            writeLValue(n->target.get(), newVal, env);
            return n->prefix ? JSValue(newVal) : JSValue(oldVal);
        }

        if (auto n = dynamic_cast<const CondNode*>(&node)) {
            return isTruthy(eval(*n->cond, env)) ? eval(*n->then, env) : eval(*n->els, env);
        }

        if (auto n = dynamic_cast<const BinNode*>(&node)) {
            if (n->op == "&&") { auto l = eval(*n->left, env); return isTruthy(l) ? eval(*n->right, env) : l; }
            if (n->op == "||") { auto l = eval(*n->left, env); return isTruthy(l) ? l : eval(*n->right, env); }
            auto left = eval(*n->left, env); auto right = eval(*n->right, env);
            return applyBinOp(n->op, left, right);
        }

        if (auto n = dynamic_cast<const ObjectNode*>(&node)) {
            auto obj = std::make_shared<JSObject>();
            for (auto& [key, valNode] : n->props) obj->set(key, eval(*valNode, env));
            return obj;
        }

        if (auto n = dynamic_cast<const ArrayNode*>(&node)) {
            auto arr = std::make_shared<std::vector<JSValue>>();
            for (auto& elemNode : n->elems) arr->push_back(eval(*elemNode, env));
            return arr;
        }

        if (auto n = dynamic_cast<const FuncExprNode*>(&node)) {
            auto func = std::make_shared<JSFunc>();
            func->params = n->params; func->body = n->body; func->closureEnv = env; func->isArrow = n->isArrow;
            return func;
        }

        if (auto n = dynamic_cast<const MemberNode*>(&node)) {
            auto obj = eval(*n->obj, env); std::string key = n->prop;
            if (std::holds_alternative<std::shared_ptr<JSObject>>(obj)) {
                auto o = std::get<std::shared_ptr<JSObject>>(obj);
                if (auto* v = o->find(key)) return *v;
                return nullptr;
            }
            if (std::holds_alternative<std::shared_ptr<std::vector<JSValue>>>(obj)) {
                return arrayMember(std::get<std::shared_ptr<std::vector<JSValue>>>(obj), key);
            }
            if (std::holds_alternative<std::string>(obj)) {
                return stringMember(std::get<std::string>(obj), key);
            }
            if (std::holds_alternative<std::shared_ptr<JSFunc>>(obj) || std::holds_alternative<NativeFunc>(obj)) {
                return functionMember(obj, key);
            }
            return JSValue(nullptr);
        }

        if (auto n = dynamic_cast<const IndexNode*>(&node)) {
            auto obj = eval(*n->obj, env); auto idx = eval(*n->index, env);
            std::string key = valueToString(idx, false);
            if (std::holds_alternative<std::shared_ptr<JSObject>>(obj)) {
                auto o = std::get<std::shared_ptr<JSObject>>(obj);
                if (auto* v = o->find(key)) return *v;
                return nullptr;
            }
            if (std::holds_alternative<std::shared_ptr<std::vector<JSValue>>>(obj)) {
                auto arr = std::get<std::shared_ptr<std::vector<JSValue>>>(obj);
                if (key == "length") return (double)arr->size();
                try { size_t i = std::stoul(key); if (i < arr->size()) return (*arr)[i]; } catch (...) {}
            }
            if (std::holds_alternative<std::string>(obj)) {
                auto& s = std::get<std::string>(obj);
                try { size_t i = std::stoul(key); if (i < s.size()) return std::string(1, s[i]); } catch (...) {}
            }
            return JSValue(nullptr);
        }

        if (auto n = dynamic_cast<const AssignNode*>(&node)) {
            JSValue rhs = eval(*n->val, env);
            JSValue newVal;
            if (n->op.empty()) newVal = rhs;
            else { JSValue cur = eval(*n->target, env); newVal = applyBinOp(n->op, cur, rhs); }
            writeLValue(n->target.get(), newVal, env);
            return newVal;
        }

        if (auto n = dynamic_cast<const VarNode*>(&node)) {
            JSValue val = nullptr; if (n->init) val = eval(*n->init, env);
            env->vars[n->name] = val; return nullptr;
        }

        if (auto n = dynamic_cast<const VarListNode*>(&node)) {
            for (auto& d : n->decls) eval(*d, env);
            return nullptr;
        }

        if (auto n = dynamic_cast<const BlockNode*>(&node)) {
            auto blockEnv = std::make_shared<Env>(); blockEnv->parent = env;
            // hoist function declarations so they're callable before their textual position
            for (auto& stmt : n->stmts) {
                if (auto f = dynamic_cast<const FuncNode*>(stmt.get())) {
                    auto func = std::make_shared<JSFunc>();
                    func->params = f->params; func->body = f->body; func->closureEnv = blockEnv;
                    blockEnv->vars[f->name] = func;
                }
            }
            JSValue res = nullptr;
            for (auto& stmt : n->stmts) res = eval(*stmt, blockEnv);
            return res;
        }

        if (auto n = dynamic_cast<const IfNode*>(&node)) {
            if (isTruthy(eval(*n->cond, env))) return eval(*n->then, env);
            else if (n->els) return eval(*n->els, env);
            return nullptr;
        }

        if (auto n = dynamic_cast<const WhileNode*>(&node)) {
            while (isTruthy(eval(*n->cond, env))) {
                try { eval(*n->body, env); }
                catch (BreakException&) { break; }
                catch (ContinueException&) { continue; }
            }
            return nullptr;
        }

        if (auto n = dynamic_cast<const ForCNode*>(&node)) {
            auto loopEnv = std::make_shared<Env>(); loopEnv->parent = env;
            if (n->init) eval(*n->init, loopEnv);
            while (!n->cond || isTruthy(eval(*n->cond, loopEnv))) {
                try { eval(*n->body, loopEnv); }
                catch (BreakException&) { break; }
                catch (ContinueException&) { /* fall through to update */ }
                if (n->update) eval(*n->update, loopEnv);
            }
            return nullptr;
        }

        if (auto n = dynamic_cast<const ForInNode*>(&node)) {
            JSValue objVal = eval(*n->objExpr, env);
            std::vector<std::string> keys;
            if (std::holds_alternative<std::shared_ptr<JSObject>>(objVal)) {
                for (auto& [k, v] : std::get<std::shared_ptr<JSObject>>(objVal)->props) keys.push_back(k);
            } else if (std::holds_alternative<std::shared_ptr<std::vector<JSValue>>>(objVal)) {
                auto arr = std::get<std::shared_ptr<std::vector<JSValue>>>(objVal);
                for (size_t i = 0; i < arr->size(); ++i) keys.push_back(std::to_string(i));
            }
            for (auto& k : keys) {
                auto loopEnv = std::make_shared<Env>(); loopEnv->parent = env;
                if (n->isVar) loopEnv->vars[n->key] = k;
                else writeLValue(&IdentNodeFor(n->key), k, env); // assign into existing binding
                try { eval(*n->body, loopEnv); }
                catch (BreakException&) { break; }
                catch (ContinueException&) { continue; }
            }
            return nullptr;
        }

        if (auto n = dynamic_cast<const BreakNode*>(&node)) { throw BreakException{}; }
        if (auto n = dynamic_cast<const ContinueNode*>(&node)) { throw ContinueException{}; }

        if (auto n = dynamic_cast<const FuncNode*>(&node)) {
            auto func = std::make_shared<JSFunc>();
            func->params = n->params; func->body = n->body; func->closureEnv = env;
            env->vars[n->name] = func; return func;
        }

        if (auto n = dynamic_cast<const RetNode*>(&node)) {
            JSValue val = nullptr; if (n->val) val = eval(*n->val, env);
            throw ReturnException{val};
        }

        if (auto n = dynamic_cast<const CallNode*>(&node)) {
            JSValue thisVal = nullptr;
            JSValue callee;
            if (auto mem = dynamic_cast<const MemberNode*>(n->callee.get())) {
                auto obj = eval(*mem->obj, env); callee = eval(*n->callee, env);
                thisVal = obj;
            } else if (auto idx = dynamic_cast<const IndexNode*>(n->callee.get())) {
                auto obj = eval(*idx->obj, env); callee = eval(*n->callee, env);
                thisVal = obj;
            } else {
                callee = eval(*n->callee, env);
            }

            std::vector<JSValue> args;
            for (auto& arg : n->args) args.push_back(eval(*arg, env));

            return callValue(callee, args, thisVal);
        }

        if (auto n = dynamic_cast<const TemplateNode*>(&node)) {
            std::string res = n->strs[0];
            for (size_t i = 0; i < n->exprs.size(); ++i) {
                res += valueToString(eval(*n->exprs[i], env), false);
                res += n->strs[i + 1];
            }
            return res;
        }

        if (auto n = dynamic_cast<const ThrowNode*>(&node)) {
            throw ThrowException{eval(*n->expr, env)};
        }

        if (auto n = dynamic_cast<const TryNode*>(&node)) {
            JSValue result = nullptr;
            std::exception_ptr pending = nullptr;
            try { result = eval(*n->body, env); }
            catch (...) { pending = std::current_exception(); }

            if (pending && n->catchBody) {
                JSValue caughtVal = nullptr;
                bool handled = true;
                try { std::rethrow_exception(pending); }
                catch (const ThrowException& te) { caughtVal = te.value; }
                catch (const std::runtime_error& re) { caughtVal = std::string(re.what()); }
                catch (...) { handled = false; } // Break/Continue/Return: not a catchable JS exception, propagate as-is
                if (handled) {
                    pending = nullptr;
                    auto catchEnv = std::make_shared<Env>(); catchEnv->parent = env;
                    if (!n->catchParam.empty()) catchEnv->vars[n->catchParam] = caughtVal;
                    try { result = eval(*n->catchBody, catchEnv); }
                    catch (...) { pending = std::current_exception(); }
                }
            }
            if (n->finallyBody) {
                try { eval(*n->finallyBody, env); }
                catch (...) { pending = std::current_exception(); } // an exception from `finally` overrides
            }
            if (pending) std::rethrow_exception(pending);
            return result;
        }

        if (auto n = dynamic_cast<const ExprStmtNode*>(&node)) return eval(*n->expr, env);
        throw std::runtime_error("Unknown node type");
    }

private:
    // small helper: build a throwaway IdentNode for writing into `for (x in obj)` without `var`
    static IdentNode& IdentNodeFor(const std::string& name) {
        static thread_local IdentNode scratch;
        scratch.name = name;
        return scratch;
    }

    JSValue functionMember(JSValue fnVal, const std::string& key) {
        Interpreter* self = this;
        if (key == "call") return NativeFunc([fnVal, self](const std::vector<JSValue>& args) -> JSValue {
            JSValue thisArg = args.empty() ? JSValue(nullptr) : args[0];
            std::vector<JSValue> rest(args.empty() ? args.begin() : args.begin() + 1, args.end());
            return self->callValue(fnVal, rest, thisArg);
        });
        if (key == "apply") return NativeFunc([fnVal, self](const std::vector<JSValue>& args) -> JSValue {
            JSValue thisArg = args.empty() ? JSValue(nullptr) : args[0];
            std::vector<JSValue> rest;
            if (args.size() > 1 && std::holds_alternative<std::shared_ptr<std::vector<JSValue>>>(args[1])) {
                auto arr = std::get<std::shared_ptr<std::vector<JSValue>>>(args[1]);
                rest = *arr;
            }
            return self->callValue(fnVal, rest, thisArg);
        });
        if (key == "bind") return NativeFunc([fnVal, self](const std::vector<JSValue>& args) -> JSValue {
            JSValue thisArg = args.empty() ? JSValue(nullptr) : args[0];
            std::vector<JSValue> boundArgs(args.empty() ? args.begin() : args.begin() + 1, args.end());
            return NativeFunc([fnVal, self, thisArg, boundArgs](const std::vector<JSValue>& callArgs) -> JSValue {
                std::vector<JSValue> allArgs = boundArgs;
                allArgs.insert(allArgs.end(), callArgs.begin(), callArgs.end());
                return self->callValue(fnVal, allArgs, thisArg);
            });
        });
        return JSValue(nullptr);
    }

    JSValue arrayMember(std::shared_ptr<std::vector<JSValue>> arr, const std::string& key) {
        Interpreter* self = this;
        if (key == "length") return (double)arr->size();
        if (key == "push") return NativeFunc([arr](const std::vector<JSValue>& args) { for (auto& a : args) arr->push_back(a); return (double)arr->size(); });
        if (key == "pop") return NativeFunc([arr](const std::vector<JSValue>& args) { (void)args; if (arr->empty()) return JSValue(nullptr); auto v = arr->back(); arr->pop_back(); return v; });
        if (key == "shift") return NativeFunc([arr](const std::vector<JSValue>& args) { (void)args; if (arr->empty()) return JSValue(nullptr); auto v = arr->front(); arr->erase(arr->begin()); return v; });
        if (key == "unshift") return NativeFunc([arr](const std::vector<JSValue>& args) { arr->insert(arr->begin(), args.begin(), args.end()); return (double)arr->size(); });
        if (key == "reverse") return NativeFunc([arr](const std::vector<JSValue>& args) -> JSValue { (void)args; std::reverse(arr->begin(), arr->end()); return arr; });
        if (key == "concat") return NativeFunc([arr](const std::vector<JSValue>& args) -> JSValue {
            auto res = std::make_shared<std::vector<JSValue>>(*arr);
            for (auto& a : args) {
                if (std::holds_alternative<std::shared_ptr<std::vector<JSValue>>>(a)) {
                    auto other = std::get<std::shared_ptr<std::vector<JSValue>>>(a);
                    res->insert(res->end(), other->begin(), other->end());
                } else res->push_back(a);
            }
            return res;
        });
        if (key == "join") return NativeFunc([arr](const std::vector<JSValue>& args) -> JSValue {
            std::string sep = args.empty() ? "," : valueToString(args[0], false);
            std::string res;
            for (size_t i = 0; i < arr->size(); ++i) { if (i) res += sep; res += valueToString((*arr)[i], false); }
            return res;
        });
        if (key == "indexOf") return NativeFunc([arr](const std::vector<JSValue>& args) -> JSValue {
            if (args.empty()) return -1.0;
            for (size_t i = 0; i < arr->size(); ++i) if (strictEquals((*arr)[i], args[0])) return (double)i;
            return -1.0;
        });
        if (key == "includes") return NativeFunc([arr](const std::vector<JSValue>& args) -> JSValue {
            if (args.empty()) return false;
            for (auto& v : *arr) if (strictEquals(v, args[0])) return true;
            return false;
        });
        if (key == "slice") return NativeFunc([arr](const std::vector<JSValue>& args) -> JSValue {
            long n = (long)arr->size();
            long start = args.size() > 0 && std::holds_alternative<double>(args[0]) ? (long)std::get<double>(args[0]) : 0;
            long end = args.size() > 1 && std::holds_alternative<double>(args[1]) ? (long)std::get<double>(args[1]) : n;
            if (start < 0) start = std::max(0L, n + start);
            if (end < 0) end = std::max(0L, n + end);
            start = std::min(start, n); end = std::min(end, n);
            auto res = std::make_shared<std::vector<JSValue>>();
            for (long i = start; i < end; ++i) res->push_back((*arr)[i]);
            return res;
        });
        if (key == "map") return NativeFunc([arr, self](const std::vector<JSValue>& args) -> JSValue {
            if (args.empty()) throw std::runtime_error("Array.map requires a callback");
            auto res = std::make_shared<std::vector<JSValue>>();
            for (size_t i = 0; i < arr->size(); ++i) res->push_back(self->callValue(args[0], {(*arr)[i], (double)i}));
            return res;
        });
        if (key == "filter") return NativeFunc([arr, self](const std::vector<JSValue>& args) -> JSValue {
            if (args.empty()) throw std::runtime_error("Array.filter requires a callback");
            auto res = std::make_shared<std::vector<JSValue>>();
            for (size_t i = 0; i < arr->size(); ++i) if (isTruthy(self->callValue(args[0], {(*arr)[i], (double)i}))) res->push_back((*arr)[i]);
            return res;
        });
        if (key == "forEach") return NativeFunc([arr, self](const std::vector<JSValue>& args) -> JSValue {
            if (args.empty()) throw std::runtime_error("Array.forEach requires a callback");
            for (size_t i = 0; i < arr->size(); ++i) self->callValue(args[0], {(*arr)[i], (double)i});
            return nullptr;
        });
        if (key == "find") return NativeFunc([arr, self](const std::vector<JSValue>& args) -> JSValue {
            if (args.empty()) throw std::runtime_error("Array.find requires a callback");
            for (size_t i = 0; i < arr->size(); ++i) if (isTruthy(self->callValue(args[0], {(*arr)[i], (double)i}))) return (*arr)[i];
            return nullptr;
        });
        if (key == "some") return NativeFunc([arr, self](const std::vector<JSValue>& args) -> JSValue {
            if (args.empty()) throw std::runtime_error("Array.some requires a callback");
            for (size_t i = 0; i < arr->size(); ++i) if (isTruthy(self->callValue(args[0], {(*arr)[i], (double)i}))) return true;
            return false;
        });
        if (key == "every") return NativeFunc([arr, self](const std::vector<JSValue>& args) -> JSValue {
            if (args.empty()) throw std::runtime_error("Array.every requires a callback");
            for (size_t i = 0; i < arr->size(); ++i) if (!isTruthy(self->callValue(args[0], {(*arr)[i], (double)i}))) return false;
            return true;
        });
        return JSValue(nullptr);
    }

    JSValue stringMember(const std::string& s, const std::string& key) {
        if (key == "length") return (double)s.size();
        if (key == "toUpperCase") return NativeFunc([s](const std::vector<JSValue>&) -> JSValue {
            std::string r = s; for (auto& c : r) c = toupper((unsigned char)c); return r; });
        if (key == "toLowerCase") return NativeFunc([s](const std::vector<JSValue>&) -> JSValue {
            std::string r = s; for (auto& c : r) c = tolower((unsigned char)c); return r; });
        if (key == "trim") return NativeFunc([s](const std::vector<JSValue>&) -> JSValue {
            size_t a = 0, b = s.size();
            while (a < b && isspace((unsigned char)s[a])) a++;
            while (b > a && isspace((unsigned char)s[b-1])) b--;
            return s.substr(a, b - a);
        });
        if (key == "charAt") return NativeFunc([s](const std::vector<JSValue>& args) -> JSValue {
            long i = args.empty() ? 0 : (long)std::get<double>(args[0]);
            if (i < 0 || i >= (long)s.size()) return std::string("");
            return std::string(1, s[i]);
        });
        if (key == "indexOf") return NativeFunc([s](const std::vector<JSValue>& args) -> JSValue {
            if (args.empty()) return -1.0;
            auto pos = s.find(valueToString(args[0], false));
            return pos == std::string::npos ? -1.0 : (double)pos;
        });
        if (key == "includes") return NativeFunc([s](const std::vector<JSValue>& args) -> JSValue {
            if (args.empty()) return false;
            return s.find(valueToString(args[0], false)) != std::string::npos;
        });
        if (key == "slice") return NativeFunc([s](const std::vector<JSValue>& args) -> JSValue {
            long n = (long)s.size();
            long start = args.size() > 0 && std::holds_alternative<double>(args[0]) ? (long)std::get<double>(args[0]) : 0;
            long end = args.size() > 1 && std::holds_alternative<double>(args[1]) ? (long)std::get<double>(args[1]) : n;
            if (start < 0) start = std::max(0L, n + start);
            if (end < 0) end = std::max(0L, n + end);
            start = std::min(start, n); end = std::min(end, n);
            if (end <= start) return std::string("");
            return s.substr(start, end - start);
        });
        if (key == "split") return NativeFunc([s](const std::vector<JSValue>& args) -> JSValue {
            auto res = std::make_shared<std::vector<JSValue>>();
            if (args.empty()) { res->push_back(s); return res; }
            std::string sep = valueToString(args[0], false);
            if (sep.empty()) { for (char c : s) res->push_back(std::string(1, c)); return res; }
            size_t start = 0, pos;
            while ((pos = s.find(sep, start)) != std::string::npos) {
                res->push_back(s.substr(start, pos - start));
                start = pos + sep.size();
            }
            res->push_back(s.substr(start));
            return res;
        });
        if (key == "repeat") return NativeFunc([s](const std::vector<JSValue>& args) -> JSValue {
            long n = args.empty() ? 0 : (long)std::get<double>(args[0]);
            std::string res; for (long i = 0; i < n; ++i) res += s;
            return res;
        });
        if (key == "replace") return NativeFunc([s](const std::vector<JSValue>& args) -> JSValue {
            if (args.size() < 2) return s;
            std::string from = valueToString(args[0], false), to = valueToString(args[1], false);
            std::string res = s;
            auto pos = res.find(from);
            if (pos != std::string::npos) res.replace(pos, from.size(), to);
            return res;
        });

        

        return JSValue(nullptr);
    }
};
