#include "src/interpreter.hpp"

// ==========================================
// 5. MAIN EXECUTION
// ==========================================

int main(int argc, char** argv) {
    if (argc < 2) { std::cerr << "Usage: " << argv[0] << " <script.js>\n"; return 1; }
    std::ifstream file(argv[1]);
    if (!file.is_open()) { std::cerr << "Error: Could not open file " << argv[1] << "\n"; return 1; }
    std::stringstream buffer; buffer << file.rdbuf();
    std::string src = buffer.str();

    try {
        auto tokens = lex(src);
        Parser parser{tokens};
        auto ast = parser.parseProgram();

        Interpreter interp;

        // Setup console
        auto consoleObj = std::make_shared<JSObject>();
        consoleObj->set("log", NativeFunc([](const std::vector<JSValue>& args) -> JSValue {
            for (size_t i = 0; i < args.size(); ++i) {
                if (i > 0) std::cout << " ";
                std::cout << valueToString(args[i], false);
            }
            std::cout << std::endl;
            return nullptr;
        }));
        interp.globalEnv->vars["console"] = consoleObj;

        // Setup JSON
        auto jsonObj = std::make_shared<JSObject>();
        jsonObj->set("stringify", NativeFunc([](const std::vector<JSValue>& args) -> JSValue {
            if (args.empty()) return nullptr;
            return valueToString(args[0], true);
        }));
        jsonObj->set("parse", NativeFunc([](const std::vector<JSValue>& args) -> JSValue {
            if (args.empty() || !std::holds_alternative<std::string>(args[0])) throw std::runtime_error("JSON.parse requires a string");
            JSONParser p{std::get<std::string>(args[0])};
            return p.parseValue();
        }));
        interp.globalEnv->vars["JSON"] = jsonObj;

        // Setup Object
        auto objectObj = std::make_shared<JSObject>();
        objectObj->set("keys", NativeFunc([](const std::vector<JSValue>& args) -> JSValue {
            auto keys = std::make_shared<std::vector<JSValue>>();
            if (args.empty() || !std::holds_alternative<std::shared_ptr<JSObject>>(args[0])) return keys;
            auto obj = std::get<std::shared_ptr<JSObject>>(args[0]);
            for (auto& [k, v] : obj->props) keys->push_back(k);
            return keys;
        }));
        objectObj->set("values", NativeFunc([](const std::vector<JSValue>& args) -> JSValue {
            auto vals = std::make_shared<std::vector<JSValue>>();
            if (args.empty() || !std::holds_alternative<std::shared_ptr<JSObject>>(args[0])) return vals;
            auto obj = std::get<std::shared_ptr<JSObject>>(args[0]);
            for (auto& [k, v] : obj->props) vals->push_back(v);
            return vals;
        }));
        interp.globalEnv->vars["Object"] = objectObj;

        // Setup Math (small but commonly needed subset)
        auto mathObj = std::make_shared<JSObject>();
        mathObj->set("floor", NativeFunc([](const std::vector<JSValue>& a) -> JSValue { return std::floor(std::get<double>(a.at(0))); }));
        mathObj->set("ceil", NativeFunc([](const std::vector<JSValue>& a) -> JSValue { return std::ceil(std::get<double>(a.at(0))); }));
        mathObj->set("round", NativeFunc([](const std::vector<JSValue>& a) -> JSValue { return std::round(std::get<double>(a.at(0))); }));
        mathObj->set("abs", NativeFunc([](const std::vector<JSValue>& a) -> JSValue { return std::fabs(std::get<double>(a.at(0))); }));
        mathObj->set("max", NativeFunc([](const std::vector<JSValue>& a) -> JSValue {
            double m = -std::numeric_limits<double>::infinity(); for (auto& v : a) m = std::max(m, std::get<double>(v)); return m; }));
        mathObj->set("min", NativeFunc([](const std::vector<JSValue>& a) -> JSValue {
            double m = std::numeric_limits<double>::infinity(); for (auto& v : a) m = std::min(m, std::get<double>(v)); return m; }));
        mathObj->set("random", NativeFunc([](const std::vector<JSValue>&) -> JSValue { return (double)rand() / ((double)RAND_MAX + 1); }));
        mathObj->set("pow", NativeFunc([](const std::vector<JSValue>& a) -> JSValue { return std::pow(std::get<double>(a.at(0)), std::get<double>(a.at(1))); }));
        mathObj->set("sqrt", NativeFunc([](const std::vector<JSValue>& a) -> JSValue { return std::sqrt(std::get<double>(a.at(0))); }));
        interp.globalEnv->vars["Math"] = mathObj;

        interp.eval(*ast, interp.globalEnv);
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }
    return 0;
}