#pragma once
#include <iostream>
#include <string>
#include <vector>
#include <unordered_map>
#include <memory>
#include <variant>
#include <stdexcept>
#include <cctype>
#include <sstream>
#include <functional>
#include <fstream>
#include <algorithm>
#include <cmath>
#include <limits>

// ==========================================
// 1. LEXER
// ==========================================

enum class TT {
    NUM, STR, ID, VAR, FUNC, RET, IF, ELSE, TRUE, FALSE, NULLL, THIS, FOR, IN,
    WHILE, BREAK, CONTINUE, TRY, CATCH, FINALLY, THROW, TYPEOF,
    PLUS, MINUS, STAR, SLASH, PERCENT, STARSTAR, EQ, EQEQ, NEQ, LT, GT, LTE, GTE,
    AND, OR, NOT, QUESTION, ARROW,
    BITAND, BITOR, BITXOR, TILDE, SHL, SHR,
    PLUSPLUS, MINUSMINUS, PLUSEQ, MINUSEQ, STAREQ, SLASHEQ,
    LPAREN, RPAREN, LBRACE, RBRACE, LBRACKET, RBRACKET, COMMA, SEMI, DOT, COLON, TEMPLATE, EOF_T
};

struct Token { TT type; std::string val; int line; };

std::vector<Token> lex(const std::string& src) {
    std::vector<Token> tokens;
    size_t i = 0;
    int line = 1;
    auto push = [&](TT t, std::string v) { tokens.push_back({t, std::move(v), line}); };
    while (i < src.size()) {
        char c = src[i];
        if (c == '\n') { line++; i++; continue; }
        if (isspace((unsigned char)c)) { i++; continue; }

        // comments
        if (c == '/' && i + 1 < src.size() && src[i+1] == '/') {
            while (i < src.size() && src[i] != '\n') i++;
            continue;
        }
        if (c == '/' && i + 1 < src.size() && src[i+1] == '*') {
            i += 2;
            while (i + 1 < src.size() && !(src[i] == '*' && src[i+1] == '/')) { if (src[i] == '\n') line++; i++; }
            i += 2;
            continue;
        }

        if (isdigit((unsigned char)c)) {
            size_t start = i;
            while (i < src.size() && (isdigit((unsigned char)src[i]) || src[i] == '.')) i++;
            push(TT::NUM, src.substr(start, i - start));
            continue;
        }
        if (c == '"' || c == '\'') {
            char quote = c; i++;
            std::string val;
            while (i < src.size() && src[i] != quote) {
                if (src[i] == '\\' && i + 1 < src.size()) {
                    char esc = src[i+1];
                    switch (esc) {
                        case 'n': val += '\n'; break;
                        case 't': val += '\t'; break;
                        case 'r': val += '\r'; break;
                        case '\\': val += '\\'; break;
                        case '\'': val += '\''; break;
                        case '"': val += '"'; break;
                        case '0': val += '\0'; break;
                        default: val += esc; break;
                    }
                    i += 2;
                } else {
                    if (src[i] == '\n') line++;
                    val += src[i]; i++;
                }
            }
            push(TT::STR, val);
            if (i < src.size()) i++;
            continue;
        }
        if (c == '`') {
            // Template literal: scanned as one raw token; the parser re-splits it into
            // literal segments and ${...} expressions (recursively lexed/parsed).
            i++;
            std::string raw;
            int braceDepth = 0;
            while (i < src.size()) {
                char ch = src[i];
                if (ch == '`' && braceDepth == 0) { i++; break; }
                if (ch == '\\' && i + 1 < src.size()) { raw += ch; raw += src[i+1]; i += 2; continue; }
                if (ch == '$' && i + 1 < src.size() && src[i+1] == '{') { braceDepth++; raw += ch; raw += src[i+1]; i += 2; continue; }
                if (braceDepth > 0 && ch == '{') braceDepth++;
                if (braceDepth > 0 && ch == '}') braceDepth--;
                if (ch == '\n') line++;
                raw += ch; i++;
            }
            push(TT::TEMPLATE, raw);
            continue;
        }
        if (isalpha((unsigned char)c) || c == '_' || c == '$') {
            size_t start = i;
            while (i < src.size() && (isalnum((unsigned char)src[i]) || src[i] == '_' || src[i] == '$')) i++;
            std::string word = src.substr(start, i - start);
            TT type = TT::ID;
            if (word == "var" || word == "let" || word == "const") type = TT::VAR;
            else if (word == "function") type = TT::FUNC;
            else if (word == "return") type = TT::RET;
            else if (word == "if") type = TT::IF;
            else if (word == "else") type = TT::ELSE;
            else if (word == "true") type = TT::TRUE;
            else if (word == "false") type = TT::FALSE;
            else if (word == "null" || word == "undefined") type = TT::NULLL;
            else if (word == "this") type = TT::THIS;
            else if (word == "for") type = TT::FOR;
            else if (word == "in") type = TT::IN;
            else if (word == "while") type = TT::WHILE;
            else if (word == "break") type = TT::BREAK;
            else if (word == "continue") type = TT::CONTINUE;
            else if (word == "try") type = TT::TRY;
            else if (word == "catch") type = TT::CATCH;
            else if (word == "finally") type = TT::FINALLY;
            else if (word == "throw") type = TT::THROW;
            else if (word == "typeof") type = TT::TYPEOF;
            push(type, word);
            continue;
        }

        auto two = [&](char second, TT ifMatch, TT otherwise, const char* s1, const char* s2) {
            if (i + 1 < src.size() && src[i+1] == second) { push(ifMatch, s2); i += 2; }
            else { push(otherwise, s1); i++; }
        };

        switch (c) {
            case '+':
                if (i+1<src.size() && src[i+1]=='+') { push(TT::PLUSPLUS, "++"); i+=2; }
                else if (i+1<src.size() && src[i+1]=='=') { push(TT::PLUSEQ, "+="); i+=2; }
                else { push(TT::PLUS, "+"); i++; }
                break;
            case '-':
                if (i+1<src.size() && src[i+1]=='-') { push(TT::MINUSMINUS, "--"); i+=2; }
                else if (i+1<src.size() && src[i+1]=='=') { push(TT::MINUSEQ, "-="); i+=2; }
                else { push(TT::MINUS, "-"); i++; }
                break;
            case '*':
                if (i+1<src.size() && src[i+1]=='*') { push(TT::STARSTAR, "**"); i+=2; }
                else if (i+1<src.size() && src[i+1]=='=') { push(TT::STAREQ, "*="); i+=2; }
                else { push(TT::STAR, "*"); i++; }
                break;
            case '/':
                if (i+1<src.size() && src[i+1]=='=') { push(TT::SLASHEQ, "/="); i+=2; }
                else { push(TT::SLASH, "/"); i++; }
                break;
            case '%': push(TT::PERCENT, "%"); i++; break;
            case '(': push(TT::LPAREN, "("); i++; break;
            case ')': push(TT::RPAREN, ")"); i++; break;
            case '{': push(TT::LBRACE, "{"); i++; break;
            case '}': push(TT::RBRACE, "}"); i++; break;
            case '[': push(TT::LBRACKET, "["); i++; break;
            case ']': push(TT::RBRACKET, "]"); i++; break;
            case ',': push(TT::COMMA, ","); i++; break;
            case ';': push(TT::SEMI, ";"); i++; break;
            case '.': push(TT::DOT, "."); i++; break;
            case ':': push(TT::COLON, ":"); i++; break;
            case '~': push(TT::TILDE, "~"); i++; break;
            case '^': push(TT::BITXOR, "^"); i++; break;
            case '?': push(TT::QUESTION, "?"); i++; break;
            case '=':
                if (i+1<src.size() && src[i+1]=='=') { push(TT::EQEQ, "=="); i+=2; }
                else if (i+1<src.size() && src[i+1]=='>') { push(TT::ARROW, "=>"); i+=2; }
                else { push(TT::EQ, "="); i++; }
                break;
            case '!': two('=', TT::NEQ, TT::NOT, "!", "!="); break;
            case '<':
                if (i+1<src.size() && src[i+1]=='<') { push(TT::SHL, "<<"); i+=2; }
                else if (i+1<src.size() && src[i+1]=='=') { push(TT::LTE, "<="); i+=2; }
                else { push(TT::LT, "<"); i++; }
                break;
            case '>':
                if (i+1<src.size() && src[i+1]=='>') { push(TT::SHR, ">>"); i+=2; }
                else if (i+1<src.size() && src[i+1]=='=') { push(TT::GTE, ">="); i+=2; }
                else { push(TT::GT, ">"); i++; }
                break;
            case '&':
                if (i+1<src.size() && src[i+1]=='&') { push(TT::AND, "&&"); i+=2; }
                else { push(TT::BITAND, "&"); i++; }
                break;
            case '|':
                if (i+1<src.size() && src[i+1]=='|') { push(TT::OR, "||"); i+=2; }
                else { push(TT::BITOR, "|"); i++; }
                break;
            default:
                throw std::runtime_error(std::string("Unexpected char: ") + c + " (line " + std::to_string(line) + ")");
        }
    }
    tokens.push_back({TT::EOF_T, "", line});
    return tokens;
}

// ==========================================
// 2. AST NODES
// ==========================================

struct Node { virtual ~Node() = default; };
struct NumNode : Node { double val; };
struct StrNode : Node { std::string val; };
struct BoolNode : Node { bool val; };
struct NullNode : Node {};
struct IdentNode : Node { std::string name; };
struct ThisNode : Node {};
struct BinNode : Node { std::string op; std::unique_ptr<Node> left, right; };
struct UnaryNode : Node { std::string op; std::unique_ptr<Node> operand; };
struct UpdateNode : Node { std::string op; bool prefix; std::unique_ptr<Node> target; };
struct CondNode : Node { std::unique_ptr<Node> cond, then, els; };
struct VarNode : Node { std::string name; std::unique_ptr<Node> init; };
struct VarListNode : Node { std::vector<std::unique_ptr<Node>> decls; }; // for `var a = 1, b = 2;` -- decls are VarNode*, evaluated in the *current* env (no new scope)
struct AssignNode : Node { std::string op; std::unique_ptr<Node> target; std::unique_ptr<Node> val; };
struct CallNode : Node { std::unique_ptr<Node> callee; std::vector<std::unique_ptr<Node>> args; };
struct MemberNode : Node { std::unique_ptr<Node> obj; std::string prop; };
struct IndexNode : Node { std::unique_ptr<Node> obj; std::unique_ptr<Node> index; };
struct BlockNode : Node { std::vector<std::unique_ptr<Node>> stmts; };
struct IfNode : Node { std::unique_ptr<Node> cond, then, els; };
struct WhileNode : Node { std::unique_ptr<Node> cond, body; };
struct ForCNode : Node { std::unique_ptr<Node> init, cond, update, body; };
struct ForInNode : Node { bool isVar; std::string key; std::unique_ptr<Node> objExpr, body; };
struct BreakNode : Node {};
struct ContinueNode : Node {};
struct FuncNode : Node { std::string name; std::vector<std::string> params; std::shared_ptr<Node> body; };
struct FuncExprNode : Node { std::vector<std::string> params; std::shared_ptr<Node> body; bool isArrow = false; };
struct TemplateNode : Node { std::vector<std::string> strs; std::vector<std::unique_ptr<Node>> exprs; }; // strs.size() == exprs.size()+1
struct TryNode : Node { std::unique_ptr<Node> body; std::string catchParam; std::unique_ptr<Node> catchBody; std::unique_ptr<Node> finallyBody; };
struct ThrowNode : Node { std::unique_ptr<Node> expr; };
struct RetNode : Node { std::unique_ptr<Node> val; };
struct ExprStmtNode : Node { std::unique_ptr<Node> expr; };
struct ObjectNode : Node { std::vector<std::pair<std::string, std::unique_ptr<Node>>> props; };
struct ArrayNode : Node { std::vector<std::unique_ptr<Node>> elems; };

// ==========================================
// 3. PARSER
// ==========================================

struct ParseError : std::runtime_error {
    ParseError(const std::string& msg, int line) : std::runtime_error(msg + " (line " + std::to_string(line) + ")") {}
};

struct Parser {
    std::vector<Token> tokens;
    size_t pos = 0;

    Token& peek() { return tokens[pos]; }
    Token& advance() { return tokens[pos++]; }
    bool match(TT t) { if (peek().type == t) { advance(); return true; } return false; }
    Token expect(TT t, const char* what) {
        if (peek().type != t) throw ParseError(std::string("Expected ") + what + " but got '" + peek().val + "'", peek().line);
        return advance();
    }
    // Semicolons are statement terminators but optional (simplified ASI: no newline-sensitivity,
    // unlike real JS -- e.g. we won't catch the classic `return\n{...}` gotcha). Consume one if present.
    void consumeSemi() { match(TT::SEMI); }

    int getPrec(TT t) {
        if (t == TT::OR) return 1;
        if (t == TT::AND) return 2;
        if (t == TT::BITOR) return 3;
        if (t == TT::BITXOR) return 4;
        if (t == TT::BITAND) return 5;
        if (t == TT::EQEQ || t == TT::NEQ) return 6;
        if (t == TT::LT || t == TT::GT || t == TT::LTE || t == TT::GTE) return 7;
        if (t == TT::SHL || t == TT::SHR) return 8;
        if (t == TT::PLUS || t == TT::MINUS) return 9;
        if (t == TT::STAR || t == TT::SLASH || t == TT::PERCENT) return 10;
        if (t == TT::STARSTAR) return 11;
        return 0;
    }

    // logical/binary precedence climbing (does NOT include ?: or assignment)
    std::unique_ptr<Node> parseBinary(int minPrec = 0) {
        auto left = parseUnary();
        while (true) {
            TT op = peek().type;
            int prec = getPrec(op);
            if (prec == 0 || prec <= minPrec) break;
            std::string opStr = advance().val;
            auto right = parseBinary(opStr == "**" ? prec - 1 : prec); // ** is right-associative
            auto bin = std::make_unique<BinNode>();
            bin->op = opStr; bin->left = std::move(left); bin->right = std::move(right);
            left = std::move(bin);
        }
        return left;
    }

    std::unique_ptr<Node> parseUnary() {
        if (match(TT::MINUS)) { auto u = std::make_unique<UnaryNode>(); u->op = "-"; u->operand = parseUnary(); return u; }
        if (match(TT::NOT))   { auto u = std::make_unique<UnaryNode>(); u->op = "!"; u->operand = parseUnary(); return u; }
        if (match(TT::TILDE)) { auto u = std::make_unique<UnaryNode>(); u->op = "~"; u->operand = parseUnary(); return u; }
        if (match(TT::TYPEOF)){ auto u = std::make_unique<UnaryNode>(); u->op = "typeof"; u->operand = parseUnary(); return u; }
        if (match(TT::PLUS))  { return parseUnary(); } // unary plus: no-op
        if (match(TT::PLUSPLUS))   { auto u = std::make_unique<UpdateNode>(); u->op = "++"; u->prefix = true; u->target = parseUnary(); return u; }
        if (match(TT::MINUSMINUS)) { auto u = std::make_unique<UpdateNode>(); u->op = "--"; u->prefix = true; u->target = parseUnary(); return u; }
        return parsePostfix(parseAtom());
    }

    std::unique_ptr<Node> parsePostfix(std::unique_ptr<Node> node) {
        while (true) {
            if (match(TT::DOT)) {
                std::string prop = advance().val; // allow keywords as prop names
                auto mem = std::make_unique<MemberNode>();
                mem->obj = std::move(node); mem->prop = prop;
                node = std::move(mem);
            } else if (match(TT::LBRACKET)) {
                auto idx = parseAssignment();
                expect(TT::RBRACKET, "]");
                auto idxNode = std::make_unique<IndexNode>();
                idxNode->obj = std::move(node); idxNode->index = std::move(idx);
                node = std::move(idxNode);
            } else if (peek().type == TT::LPAREN) {
                advance();
                std::vector<std::unique_ptr<Node>> args;
                if (peek().type != TT::RPAREN) {
                    args.push_back(parseAssignment());
                    while (match(TT::COMMA)) args.push_back(parseAssignment());
                }
                expect(TT::RPAREN, ")");
                auto call = std::make_unique<CallNode>();
                call->callee = std::move(node); call->args = std::move(args);
                node = std::move(call);
            } else break;
        }
        if (match(TT::PLUSPLUS))   { auto u = std::make_unique<UpdateNode>(); u->op = "++"; u->prefix = false; u->target = std::move(node); return u; }
        if (match(TT::MINUSMINUS)) { auto u = std::make_unique<UpdateNode>(); u->op = "--"; u->prefix = false; u->target = std::move(node); return u; }
        return node;
    }

    // From the current LPAREN, scan forward (respecting nesting) to see whether the matching
    // RPAREN is immediately followed by '=>' -- used to disambiguate `(a, b) => ...` from a
    // plain parenthesized expression without a full backtracking parse.
    bool arrowFollowsParen() {
        size_t p = pos + 1; // just past the '('
        int depth = 1;
        while (p < tokens.size() && depth > 0) {
            if (tokens[p].type == TT::LPAREN) depth++;
            else if (tokens[p].type == TT::RPAREN) depth--;
            p++;
        }
        return p < tokens.size() && tokens[p].type == TT::ARROW;
    }

    std::unique_ptr<Node> finishArrowBody(std::vector<std::string> params) {
        expect(TT::ARROW, "=>");
        auto node = std::make_unique<FuncExprNode>();
        node->isArrow = true;
        node->params = std::move(params);
        if (peek().type == TT::LBRACE) {
            auto body = std::make_shared<BlockNode>();
            advance();
            while (peek().type != TT::RBRACE && peek().type != TT::EOF_T) body->stmts.push_back(parseStmt());
            expect(TT::RBRACE, "}");
            node->body = body;
        } else {
            // Expression body desugars to an implicit `return expr;`
            auto retNode = std::make_unique<RetNode>();
            retNode->val = parseAssignment();
            auto body = std::make_shared<BlockNode>();
            body->stmts.push_back(std::move(retNode));
            node->body = body;
        }
        return node;
    }

    std::unique_ptr<Node> parseTemplateLiteral(const std::string& raw) {
        auto node = std::make_unique<TemplateNode>();
        std::string cur;
        size_t i = 0;
        auto decode = [](const std::string& s) {
            std::string out;
            for (size_t j = 0; j < s.size(); ++j) {
                if (s[j] == '\\' && j + 1 < s.size()) {
                    char e = s[j+1];
                    switch (e) {
                        case 'n': out += '\n'; break; case 't': out += '\t'; break;
                        case 'r': out += '\r'; break; case '\\': out += '\\'; break;
                        case '`': out += '`'; break; case '$': out += '$'; break;
                        default: out += e; break;
                    }
                    j++;
                } else out += s[j];
            }
            return out;
        };
        while (i < raw.size()) {
            if (raw[i] == '$' && i + 1 < raw.size() && raw[i+1] == '{') {
                node->strs.push_back(decode(cur)); cur.clear();
                i += 2;
                int depth = 1;
                size_t start = i;
                while (i < raw.size() && depth > 0) {
                    if (raw[i] == '{') depth++;
                    else if (raw[i] == '}') { depth--; if (depth == 0) break; }
                    i++;
                }
                std::string exprSrc = raw.substr(start, i - start);
                if (i < raw.size()) i++; // consume '}'
                auto subTokens = lex(exprSrc);
                Parser subParser{subTokens};
                node->exprs.push_back(subParser.parseAssignment());
            } else {
                cur += raw[i]; i++;
            }
        }
        node->strs.push_back(decode(cur));
        return node;
    }

    std::unique_ptr<Node> parseAtom() {
        int ln = peek().line;
        if (match(TT::NUM)) { auto n = std::make_unique<NumNode>(); n->val = std::stod(tokens[pos-1].val); return n; }
        if (match(TT::STR)) { auto n = std::make_unique<StrNode>(); n->val = tokens[pos-1].val; return n; }
        if (match(TT::TEMPLATE)) { return parseTemplateLiteral(tokens[pos-1].val); }
        if (match(TT::TRUE)) { auto n = std::make_unique<BoolNode>(); n->val = true; return n; }
        if (match(TT::FALSE)) { auto n = std::make_unique<BoolNode>(); n->val = false; return n; }
        if (match(TT::NULLL)) return std::make_unique<NullNode>();
        if (match(TT::THIS)) return std::make_unique<ThisNode>();

        // Arrow function, single bare parameter: `x => ...`
        if (peek().type == TT::ID && tokens[pos+1].type == TT::ARROW) {
            std::string param = advance().val;
            return finishArrowBody({param});
        }

        if (match(TT::FUNC)) {
            if (peek().type == TT::ID) advance(); // optional name on function expressions (ignored/no self-ref binding)
            expect(TT::LPAREN, "(");
            std::vector<std::string> params;
            if (peek().type != TT::RPAREN) {
                params.push_back(expect(TT::ID, "parameter name").val);
                while (match(TT::COMMA)) params.push_back(expect(TT::ID, "parameter name").val);
            }
            expect(TT::RPAREN, ")");
            auto body = std::make_shared<BlockNode>();
            expect(TT::LBRACE, "{");
            while (peek().type != TT::RBRACE && peek().type != TT::EOF_T) body->stmts.push_back(parseStmt());
            expect(TT::RBRACE, "}");
            auto node = std::make_unique<FuncExprNode>();
            node->params = std::move(params); node->body = body;
            return node;
        }

        if (match(TT::LBRACE)) {
            auto node = std::make_unique<ObjectNode>();
            if (peek().type != TT::RBRACE) {
                do {
                    if (peek().type == TT::RBRACE) break; // trailing comma
                    std::string key = advance().val; // accepts ID, STR, NUM as keys
                    expect(TT::COLON, ":");
                    node->props.push_back({key, parseAssignment()});
                } while (match(TT::COMMA));
            }
            expect(TT::RBRACE, "}");
            return node;
        }

        if (match(TT::LBRACKET)) {
            auto node = std::make_unique<ArrayNode>();
            if (peek().type != TT::RBRACKET) {
                do {
                    if (peek().type == TT::RBRACKET) break; // trailing comma
                    node->elems.push_back(parseAssignment());
                } while (match(TT::COMMA));
            }
            expect(TT::RBRACKET, "]");
            return node;
        }

        if (match(TT::ID)) {
            auto n = std::make_unique<IdentNode>(); n->name = tokens[pos-1].val; return n;
        }

        if (peek().type == TT::LPAREN && arrowFollowsParen()) {
            advance(); // consume '('
            std::vector<std::string> params;
            if (peek().type != TT::RPAREN) {
                params.push_back(expect(TT::ID, "parameter name").val);
                while (match(TT::COMMA)) params.push_back(expect(TT::ID, "parameter name").val);
            }
            expect(TT::RPAREN, ")");
            return finishArrowBody(std::move(params));
        }

        if (match(TT::LPAREN)) {
            auto expr = parseAssignment();
            expect(TT::RPAREN, ")");
            return expr;
        }
        throw ParseError("Unexpected token '" + peek().val + "' in expression", ln);
    }

    std::unique_ptr<Node> parseConditional() {
        auto cond = parseBinary();
        if (match(TT::QUESTION)) {
            auto node = std::make_unique<CondNode>();
            node->cond = std::move(cond);
            node->then = parseAssignment();
            expect(TT::COLON, ":");
            node->els = parseAssignment();
            return node;
        }
        return cond;
    }

    std::unique_ptr<Node> parseAssignment() {
        auto left = parseConditional();
        static const std::unordered_map<int, std::string> compoundOps = {
            {(int)TT::PLUSEQ, "+"}, {(int)TT::MINUSEQ, "-"}, {(int)TT::STAREQ, "*"}, {(int)TT::SLASHEQ, "/"}
        };
        if (match(TT::EQ)) {
            auto node = std::make_unique<AssignNode>();
            node->target = std::move(left); node->val = parseAssignment();
            return node;
        }
        auto it = compoundOps.find((int)peek().type);
        if (it != compoundOps.end()) {
            advance();
            auto node = std::make_unique<AssignNode>();
            node->op = it->second;
            node->target = std::move(left); node->val = parseAssignment();
            return node;
        }
        return left;
    }

    // Parses a statement-like construct used inside for(;;) header slots: expression or var-decl, no trailing semicolon consumed here.
    std::unique_ptr<Node> parseForInit() {
        if (match(TT::VAR)) {
            auto group = std::make_unique<VarListNode>();
            do {
                std::string name = expect(TT::ID, "identifier").val;
                std::unique_ptr<Node> init = nullptr;
                if (match(TT::EQ)) init = parseAssignment();
                auto node = std::make_unique<VarNode>();
                node->name = name; node->init = std::move(init);
                group->decls.push_back(std::move(node));
            } while (match(TT::COMMA));
            if (group->decls.size() == 1) return std::move(group->decls[0]);
            return group;
        }
        auto expr = parseAssignment();
        auto node = std::make_unique<ExprStmtNode>(); node->expr = std::move(expr);
        return node;
    }

    std::unique_ptr<Node> parseStmt() {
        if (match(TT::VAR)) {
            auto group = std::make_unique<VarListNode>();
            do {
                std::string name = expect(TT::ID, "identifier").val;
                std::unique_ptr<Node> init = nullptr;
                if (match(TT::EQ)) init = parseAssignment();
                auto node = std::make_unique<VarNode>();
                node->name = name; node->init = std::move(init);
                group->decls.push_back(std::move(node));
            } while (match(TT::COMMA));
            consumeSemi();
            if (group->decls.size() == 1) return std::move(group->decls[0]);
            return group;
        }
        if (match(TT::FUNC)) {
            std::string name = expect(TT::ID, "function name").val;
            expect(TT::LPAREN, "(");
            std::vector<std::string> params;
            if (peek().type != TT::RPAREN) {
                params.push_back(expect(TT::ID, "parameter name").val);
                while (match(TT::COMMA)) params.push_back(expect(TT::ID, "parameter name").val);
            }
            expect(TT::RPAREN, ")");
            auto body = std::make_shared<BlockNode>();
            expect(TT::LBRACE, "{");
            while (peek().type != TT::RBRACE && peek().type != TT::EOF_T) body->stmts.push_back(parseStmt());
            expect(TT::RBRACE, "}");

            auto node = std::make_unique<FuncNode>();
            node->name = name; node->params = std::move(params); node->body = body;
            return node;
        }
        if (match(TT::IF)) {
            expect(TT::LPAREN, "("); auto cond = parseAssignment(); expect(TT::RPAREN, ")");
            auto then = parseStmt();
            std::unique_ptr<Node> els = nullptr;
            if (match(TT::ELSE)) els = parseStmt();
            auto node = std::make_unique<IfNode>();
            node->cond = std::move(cond); node->then = std::move(then); node->els = std::move(els);
            return node;
        }
        if (match(TT::WHILE)) {
            expect(TT::LPAREN, "("); auto cond = parseAssignment(); expect(TT::RPAREN, ")");
            auto body = parseStmt();
            auto node = std::make_unique<WhileNode>();
            node->cond = std::move(cond); node->body = std::move(body);
            return node;
        }
        if (match(TT::BREAK)) { consumeSemi(); return std::make_unique<BreakNode>(); }
        if (match(TT::CONTINUE)) { consumeSemi(); return std::make_unique<ContinueNode>(); }
        if (match(TT::FOR)) {
            expect(TT::LPAREN, "(");
            // Look ahead for `for (var? ID in expr)`
            size_t save = pos;
            bool isVarForIn = false;
            bool sawVar = false;
            if (peek().type == TT::VAR) { sawVar = true; pos++; }
            if (peek().type == TT::ID && tokens[pos+1].type == TT::IN) {
                isVarForIn = true;
            }
            pos = save;

            if (isVarForIn) {
                bool isVar = match(TT::VAR);
                std::string key = expect(TT::ID, "identifier").val;
                expect(TT::IN, "in");
                auto objExpr = parseAssignment();
                expect(TT::RPAREN, ")");
                auto body = parseStmt();
                auto node = std::make_unique<ForInNode>();
                node->isVar = isVar; node->key = key; node->objExpr = std::move(objExpr); node->body = std::move(body);
                return node;
            }
            (void)sawVar;

            // C-style for(init; cond; update)
            std::unique_ptr<Node> init = nullptr;
            if (peek().type != TT::SEMI) init = parseForInit();
            expect(TT::SEMI, ";");
            std::unique_ptr<Node> cond = nullptr;
            if (peek().type != TT::SEMI) cond = parseAssignment();
            expect(TT::SEMI, ";");
            std::unique_ptr<Node> update = nullptr;
            if (peek().type != TT::RPAREN) update = parseAssignment();
            expect(TT::RPAREN, ")");
            auto body = parseStmt();

            auto node = std::make_unique<ForCNode>();
            node->init = std::move(init); node->cond = std::move(cond);
            node->update = std::move(update); node->body = std::move(body);
            return node;
        }
        if (match(TT::RET)) {
            int retLine = tokens[pos-1].line;
            std::unique_ptr<Node> val = nullptr;
            // Restricted production: a newline right after `return` ends the statement with no
            // value (matches real JS ASI behavior for this specific, commonly-hit gotcha).
            if (peek().type != TT::SEMI && peek().type != TT::RBRACE && peek().type != TT::EOF_T && peek().line == retLine) {
                val = parseAssignment();
            }
            consumeSemi();
            auto node = std::make_unique<RetNode>(); node->val = std::move(val);
            return node;
        }
        if (match(TT::THROW)) {
            auto expr = parseAssignment();
            consumeSemi();
            auto node = std::make_unique<ThrowNode>(); node->expr = std::move(expr);
            return node;
        }
        if (match(TT::TRY)) {
            expect(TT::LBRACE, "{");
            auto body = std::make_unique<BlockNode>();
            while (peek().type != TT::RBRACE && peek().type != TT::EOF_T) body->stmts.push_back(parseStmt());
            expect(TT::RBRACE, "}");

            std::string catchParam;
            std::unique_ptr<Node> catchBody = nullptr;
            std::unique_ptr<Node> finallyBody = nullptr;
            if (match(TT::CATCH)) {
                if (match(TT::LPAREN)) { catchParam = expect(TT::ID, "identifier").val; expect(TT::RPAREN, ")"); }
                expect(TT::LBRACE, "{");
                auto cb = std::make_unique<BlockNode>();
                while (peek().type != TT::RBRACE && peek().type != TT::EOF_T) cb->stmts.push_back(parseStmt());
                expect(TT::RBRACE, "}");
                catchBody = std::move(cb);
            }
            if (match(TT::FINALLY)) {
                expect(TT::LBRACE, "{");
                auto fb = std::make_unique<BlockNode>();
                while (peek().type != TT::RBRACE && peek().type != TT::EOF_T) fb->stmts.push_back(parseStmt());
                expect(TT::RBRACE, "}");
                finallyBody = std::move(fb);
            }
            if (!catchBody && !finallyBody) throw ParseError("'try' requires a 'catch' or 'finally' block", tokens[pos-1].line);

            auto node = std::make_unique<TryNode>();
            node->body = std::move(body); node->catchParam = catchParam;
            node->catchBody = std::move(catchBody); node->finallyBody = std::move(finallyBody);
            return node;
        }
        if (match(TT::LBRACE)) {
            auto block = std::make_unique<BlockNode>();
            while (peek().type != TT::RBRACE && peek().type != TT::EOF_T) block->stmts.push_back(parseStmt());
            expect(TT::RBRACE, "}");
            return block;
        }
        if (match(TT::SEMI)) {
            // empty statement
            return std::make_unique<BlockNode>();
        }

        auto expr = parseAssignment();
        consumeSemi();
        auto node = std::make_unique<ExprStmtNode>(); node->expr = std::move(expr);
        return node;
    }

    std::unique_ptr<Node> parseProgram() {
        auto block = std::make_unique<BlockNode>();
        while (peek().type != TT::EOF_T) block->stmts.push_back(parseStmt());
        return block;
    }
};
