#ifndef LITEHTML_CSS_PARSER_H
#define LITEHTML_CSS_PARSER_H

#include "css_tokenizer.h"
#include "stylesheet.h"
#include <functional>

namespace litehtml
{

    class css_parser
    {
        css_token_vector        m_tokens;
        const css_token_vector* m_input = nullptr;
        int                     m_index = 0;

        const css_token_vector& tokens() const
        {
            return m_input ? *m_input : m_tokens;
        }

        const css_token& next_token();
        const css_token& peek_token();
        // Returns a token being finally consumed: moved out if the parser owns its tokens, copied otherwise.
        css_token take(const css_token& token);

        // Number of component values a block or function starting at the current token will hold.
        int count_component_values(int closing) const;

      public:
        css_parser() = default;
        css_parser(const css_token_vector& tokens) :
            m_tokens(tokens)
        {
        }
        css_parser(css_token_vector&& tokens) :
            m_tokens(std::move(tokens))
        {
        }

        // Borrowed tokens must remain alive and unchanged until parsing finishes.
        static css_parser borrow_tokens(const css_token_vector& tokens)
        {
            css_parser parser;
            parser.m_input = &tokens;
            return parser;
        }
        static css_parser borrow_tokens(css_token_vector&& tokens)       = delete;
        static css_parser borrow_tokens(const css_token_vector&& tokens) = delete;

        static raw_rule::vector parse_stylesheet(const std::string& input, bool top_level);
        static raw_rule::vector parse_stylesheet(const css_token_vector& input, bool top_level);
        static raw_rule::vector parse_stylesheet(css_token_vector&& input, bool top_level);
        raw_rule::vector        consume_list_of_rules(bool top_level);
        raw_rule::ptr           consume_qualified_rule(bool nested = false);
        raw_rule::ptr           consume_at_rule();
        css_token               consume_simple_block(char opening_bracket);
        css_token               consume_component_value();
        css_token               consume_function(const std::string& name);

        raw_declaration consume_declaration(bool nested = false);
        void consume_style_block_contents(/*out*/ raw_declaration::vector& decls, /*out*/ raw_rule::vector& rules);
    };

    using keep_whitespace_fn = std::function<bool(const css_token& left, const css_token& right)>;
    void remove_whitespace(css_token_vector& tokens, const keep_whitespace_fn& keep_whitespace = nullptr);

    enum
    {
        f_componentize      = 1,
        f_remove_whitespace = 2
    };
    css_token_vector normalize(css_token_vector input, int options = 0,
                               const keep_whitespace_fn& keep_whitespace = nullptr);
    css_token_vector normalize(std::string input, int options = 0, const keep_whitespace_fn& keep_whitespace = nullptr);

    std::vector<css_token_vector> parse_comma_separated_list(const css_token_vector& tokens);
    bool                          is_declaration_value(const css_token_vector& tokens, int index = 0);
    bool                          is_any_value(const css_token_vector& tokens);
    bool                          skip_whitespace(const css_token_vector& tokens, int& index);

} // namespace litehtml

#endif // LITEHTML_CSS_PARSER_H
