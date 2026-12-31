#include "html.h"
#include "document.h"
#include "document_container.h"
#include "el_anchor.h"
#include "el_base.h"
#include "el_body.h"
#include "el_break.h"
#include "el_button.h"
#include "el_canvas.h"
#include "el_iframe.h"
#include "el_form.h"
#include "el_cdata.h"
#include "el_comment.h"
#include "el_details.h"
#include "el_div.h"
#include "element.h"
#include "el_font.h"
#include "el_image.h"
#include "el_input.h"
#include "el_label.h"
#include "el_link.h"
#include "el_optgroup.h"
#include "el_option.h"
#include "el_para.h"
#include "el_script.h"
#include "el_select.h"
#include "el_space.h"
#include "el_style.h"
#include "el_summary.h"
#include "el_svg.h"
#include "el_table.h"
#include "el_td.h"
#include "el_text.h"
#include "el_textarea.h"
#include "el_title.h"
#include "el_tr.h"
#include "gumbo.h"
#include "html_tag.h"
#include "render_block.h"
#include "render_item.h"
#include "render_table.h"
#include "stylesheet.h"
#include "perf.h"
#include "types.h"
#include <algorithm>
#include <map>
#include <unordered_map>
#include <vector>

namespace litehtml
{

    namespace
    {
        // https://drafts.csswg.org/css-cascade-5/#layer-ordering
        // Cascade layers are ordered by their first declaration, so an earlier copy of a repeated linked stylesheet
        // still contributes to the layer order. @import can bring layer declarations from another stylesheet, so it
        // counts as well. This is a best-effort check for standard @layer/@import syntax.
        bool may_declare_layers(const std::string& css)
        {
            const auto contains = [&css](const char* keyword) {
                const size_t length = strlen(keyword);
                for(size_t i = 0; i + length <= css.size(); i++)
                {
                    size_t j = 0;
                    while(j < length && lowcase(static_cast<unsigned char>(css[i + j])) == keyword[j])
                    {
                        j++;
                    }
                    if(j == length)
                    {
                        return true;
                    }
                }
                return false;
            };
            return contains("@layer") || contains("@import");
        }

        // Marks linked stylesheets that are loaded again later from the same URL, base URL and media. Every rule of
        // such a sheet is overridden by the same rule of the later copy, so skipping it doesn't change the cascade.
        // Stylesheets that may declare cascade layers are not skipped: their first copy has to establish the layer
        // order even though only the last copy's declarations survive.
        std::vector<bool> find_overridden_duplicates(const css_text::vector& sheets)
        {
            std::vector<bool>                                    skip(sheets.size(), false);
            std::unordered_map<std::string, std::vector<size_t>> later; // url -> indices of later sheets
            for(size_t i = sheets.size(); i-- > 0;)
            {
                const auto& sheet = sheets[i];
                if(sheet.url.empty())
                {
                    continue;
                }
                auto& same = later[sheet.url];
                for(size_t j : same)
                {
                    if(sheets[j].url == sheet.url && sheets[j].baseurl == sheet.baseurl &&
                       sheets[j].media == sheet.media)
                    {
                        skip[i] = !may_declare_layers(sheet.text);
                        break;
                    }
                }
                if(!skip[i])
                {
                    same.push_back(i);
                }
            }
            return skip;
        }

        // Focus navigation order: positive tabindex values first in ascending order, then the elements
        // with tabindex 0 or without an explicit tabindex in document order.
        int focus_order_index(const element::ptr& el)
        {
            const auto tab_index = el->tab_index();
            return tab_index && *tab_index > 0 ? *tab_index : 0;
        }

        // Pre-parse the static UA quirks stylesheet once; it has no @media/@import/url() rules
        // and is never mutated after sort_selectors().
        const css& pre_parsed_quirks_css()
        {
            static const css sheet = [] {
                css s;
                s.set_cascade_scope(cascade_scope_user_agent);
                s.parse_css_stylesheet(std::string(quirks_css), "", nullptr);
                s.sort_selectors();
                return s;
            }();
            return sheet;
        }

        // Returns the exact source text of an element, including its end tag. Gumbo keeps offsets into
        // the parsed buffer, so the SVG markup can be replayed to the container without reserializing
        // the element tree.
        std::string get_source_text(const GumboNode* node, const std::string& source)
        {
            const auto& element = node->v.element;
            if(!element.original_tag.data || element.start_pos.offset >= source.size())
            {
                return {};
            }

            size_t end = element.start_pos.offset + element.original_tag.length;
            if(element.original_end_tag.data && element.original_end_tag.length &&
               element.end_pos.offset >= element.start_pos.offset)
            {
                end = element.end_pos.offset + element.original_end_tag.length;
            }
            end = std::min(end, source.size());
            if(end <= element.start_pos.offset)
            {
                return {};
            }
            return source.substr(element.start_pos.offset, end - element.start_pos.offset);
        }
    } // namespace

    document::document(document_container* container)
    {
        m_container = container;
        // Cascade scopes keep origins apart; see style.h. Layers are local to the stylesheet tree of one origin.
        m_styles.set_cascade_scope(cascade_scope_author);
    }

    document::~document()
    {
        m_over_element = m_active_element = nullptr;
        if(m_container)
        {
            for(auto& font : m_fonts)
            {
                m_container->delete_font(font.second.font);
            }
        }
    }

    std::pair<document::ptr, std::shared_ptr<element>> document::parse_document_from_string(
        const estring& str, document_container* container)
    {
        // Create litehtml::document
        document::ptr doc = std::make_shared<document>(container);

        // Parse document into GumboOutput
        GumboOutput* output = nullptr;
        {
            LITEHTML_PERF_SCOPE("parse: document::parse_html");
            output = doc->parse_html(str);
        }

        // mode must be set before doc->create_node because it is used in html_tag::set_attr
        switch(output->document->v.document.doc_type_quirks_mode)
        {
        case GUMBO_DOCTYPE_NO_QUIRKS:
            doc->m_mode = no_quirks_mode;
            break;
        case GUMBO_DOCTYPE_QUIRKS:
            doc->m_mode = quirks_mode;
            break;
        case GUMBO_DOCTYPE_LIMITED_QUIRKS:
            doc->m_mode = limited_quirks_mode;
            break;
        }

        // Create litehtml::elements.
        elements_list root_elements;
        root_elements.reserve(1);
        {
            LITEHTML_PERF_SCOPE("parse: document::create_node");
            doc->create_node(output->root, root_elements, true, true, &doc->m_text);
        }
        element::ptr root;
        if(!root_elements.empty())
        {
            root = root_elements.back();
        }

        // Destroy GumboOutput
        gumbo_destroy_output(&kGumboDefaultOptions, output);

        return {std::move(doc), std::move(root)};
    }

    document::ptr document::createFromString(const estring& str, document_container* container,
                                             const std::string& master_styles, const std::string& user_styles)
    {
        auto [doc, root] = parse_document_from_string(str, container);

        {
            LITEHTML_PERF_SCOPE("parse: document::finalize_from_external_root");
            doc->finalize_from_external_root(root, master_styles, user_styles);
        }

        return doc;
    }

    document::ptr document::createFromString(const estring& str, document_container* container,
                                             const std::shared_ptr<css>& master_css,
                                             const std::shared_ptr<css>& user_css)
    {
        auto [doc, root] = parse_document_from_string(str, container);

        {
            LITEHTML_PERF_SCOPE("parse: document::finalize_from_external_root");
            doc->finalize_from_external_root(root, master_css, user_css);
        }

        return doc;
    }

    void document::set_document_mode(document_mode mode)
    {
        m_mode = mode;
    }

    void document::finalize_from_external_root(const std::shared_ptr<element>& root, const std::string& master_styles,
                                               const std::string& user_styles)
    {
        if(m_finalized)
        {
            return;
        }

        std::shared_ptr<css> parsed_master;
        if(!master_styles.empty())
        {
            LITEHTML_PERF_SCOPE("parse: parse_master_styles");
            parsed_master = std::make_shared<css>();
            parsed_master->set_cascade_scope(cascade_scope_user_agent);
            parsed_master->parse_css_stylesheet(master_styles, "", shared_from_this());
            parsed_master->sort_selectors();
        }

        std::shared_ptr<css> parsed_user;
        if(!user_styles.empty())
        {
            LITEHTML_PERF_SCOPE("parse: parse_user_styles");
            parsed_user = std::make_shared<css>();
            parsed_user->set_cascade_scope(cascade_scope_user);
            parsed_user->parse_css_stylesheet(user_styles, "", shared_from_this());
            parsed_user->sort_selectors();
        }

        finalize_from_external_root(root, parsed_master, parsed_user);
    }

    void document::finalize_from_external_root(const std::shared_ptr<element>& root,
                                               const std::shared_ptr<css>&     master_css,
                                               const std::shared_ptr<css>&     user_css)
    {
        // Finalization accumulates state that is never rolled back: the parsed stylesheets, the media
        // lists, the tabular elements, the render tree, and the used selectors of every element. A
        // second run would duplicate all of it, so a document is finalized once, exactly like a parsed
        // one. Build a new document to rebuild.
        if(m_finalized)
        {
            return;
        }
        m_finalized = true;

        m_root       = root;
        m_master_css = master_css;
        m_user_css   = user_css;

        // Let's process created elements tree
        if(m_root)
        {
            container()->get_media_features(m_media);

            m_root->set_pseudo_class(_root_, true);

            // apply master CSS (and UA quirks stylesheet in quirks mode)
            {
                LITEHTML_PERF_SCOPE("parse: apply_master_stylesheet");
                if(m_master_css)
                {
                    m_root->apply_stylesheet(*m_master_css);
                }
                if(m_mode == quirks_mode)
                {
                    m_root->apply_stylesheet(pre_parsed_quirks_css());
                }
            }

            // parse elements attributes
            {
                LITEHTML_PERF_SCOPE("parse: parse_attributes");
                m_root->parse_attributes();
            }

            // parse style sheets linked in document
            auto skip = find_overridden_duplicates(m_css);
            for(size_t i = 0; i < m_css.size(); i++)
            {
                if(skip[i])
                {
                    continue;
                }
                const auto&                css = m_css[i];
                media_query_list_list::ptr media;
                if(css.media != "")
                {
                    auto mq_list = parse_media_query_list(css.media, shared_from_this());
                    media        = std::make_shared<media_query_list_list>();
                    media->add(mq_list);
                }
                {
                    LITEHTML_PERF_SCOPE("parse: parse_linked_styles");
                    m_styles.parse_css_stylesheet(css.text, css.baseurl, shared_from_this(), media);
                }
            }
            // Sort css selectors using CSS rules.
            {
                LITEHTML_PERF_SCOPE("parse: sort_selectors");
                m_styles.sort_selectors();
            }

            // Apply media features.
            {
                LITEHTML_PERF_SCOPE("parse: update_media_lists");
                update_media_lists(m_media);
            }

            // Collect the universal ::selection rules once, so the UA default does not allocate a
            // style object for every element.
            {
                LITEHTML_PERF_SCOPE("parse: collect_selection_styles");
                if(m_master_css)
                {
                    collect_selection_styles(*m_master_css);
                }
                collect_selection_styles(m_styles);
                if(m_user_css)
                {
                    collect_selection_styles(*m_user_css);
                }
                rebuild_selection_style();
            }

            {
                LITEHTML_PERF_SCOPE("parse: apply_parsed_styles");
                // Apply parsed styles.
                m_root->apply_stylesheet(m_styles);
            }

            if(m_user_css)
            {
                LITEHTML_PERF_SCOPE("parse: apply_user_styles");
                // Apply user styles if any
                m_root->apply_stylesheet(*m_user_css);
            }

            {
                LITEHTML_PERF_SCOPE("parse: compute_styles");
                // Initialize element::m_css
                m_root->compute_styles();
            }

            {
                LITEHTML_PERF_SCOPE("parse: resolve_generated_quotes");
                resolve_generated_quotes();
            }

            {
                LITEHTML_PERF_SCOPE("parse: rebuild_render_tree");
                rebuild_render_tree();
            }
        }
    }

    // https://html.spec.whatwg.org/multipage/parsing.html#change-the-encoding
    encoding adjust_meta_encoding(encoding meta_encoding, encoding current_encoding)
    {
        // 1.
        if(current_encoding == encoding::utf_16le || current_encoding == encoding::utf_16be)
        {
            return current_encoding;
        }

        // 2.
        if(meta_encoding == encoding::utf_16le || meta_encoding == encoding::utf_16be)
        {
            return encoding::utf_8;
        }

        // 3.
        if(meta_encoding == encoding::x_user_defined)
        {
            return encoding::windows_1252;
        }

        // 4,5,6.
        return meta_encoding;
    }

    // https://html.spec.whatwg.org/multipage/parsing.html#parsing-main-inhead:change-the-encoding
    encoding get_meta_encoding(GumboNode* root)
    {
        // find <head>
        GumboNode* head = nullptr;
        for(size_t i = 0; i < root->v.element.children.length; i++)
        {
            auto* node = static_cast<GumboNode*>(root->v.element.children.data[i]);
            if(node->type == GUMBO_NODE_ELEMENT && node->v.element.tag == GUMBO_TAG_HEAD)
            {
                head = node;
                break;
            }
        }
        if(!head)
        {
            return encoding::null;
        }

        // go through <meta> tags in <head>
        for(size_t i = 0; i < head->v.element.children.length; i++)
        {
            auto* node = static_cast<GumboNode*>(head->v.element.children.data[i]);
            if(node->type != GUMBO_NODE_ELEMENT || node->v.element.tag != GUMBO_TAG_META)
            {
                continue;
            }

            auto* charset    = gumbo_get_attribute(&node->v.element.attributes, "charset");
            auto* http_equiv = gumbo_get_attribute(&node->v.element.attributes, "http-equiv");
            auto* content    = gumbo_get_attribute(&node->v.element.attributes, "content");
            // 1. If the element has a charset attribute...
            if(charset)
            {
                auto encoding = get_encoding(charset->value);
                if(encoding != encoding::null)
                {
                    return encoding;
                }
            }
            // 2. Otherwise, if the element has an http-equiv attribute...
            else if(http_equiv && t_strcasecmp(http_equiv->value, "content-type") == 0 && content)
            {
                auto encoding = extract_encoding_from_meta_element(content->value);
                if(encoding != encoding::null)
                {
                    return encoding;
                }
            }
        }

        return encoding::null;
    }

    void assign_source(std::string& text, const estring& source, encoding source_encoding)
    {
        if(source_encoding == encoding::utf_8)
        {
            const size_t bom_size = bom_sniff(source) == encoding::utf_8 ? 3 : 0;
            text.assign(source, bom_size, std::string::npos);
            return;
        }
        text.clear();
        decode(source, source_encoding, text);
    }

    // substitute for gumbo_parse that handles encodings
    GumboOutput* document::parse_html(estring str)
    {
        // https://html.spec.whatwg.org/multipage/parsing.html#the-input-byte-stream
        encoding_sniffing_algorithm(str);
        // cannot store output in local variable because gumbo keeps pointers into it,
        // which will be accessed later in gumbo_tag_from_original_text
        assign_source(m_text, str, str.encoding);

        // Gumbo does not support callbacks on node creation, so we cannot change encoding while parsing.
        // Instead, we parse entire file and then handle <meta> tags.

        // Using gumbo_parse_with_options to pass string length (m_text may contain NUL chars).
        GumboOutput* output = gumbo_parse_with_options(&kGumboDefaultOptions, m_text.data(), m_text.size());

        if(str.confidence == confidence::certain)
        {
            return output;
        }

        // Otherwise: confidence is tentative.

        // If valid HTML encoding is specified in <meta> tag...
        encoding meta_encoding = get_meta_encoding(output->root);
        if(meta_encoding != encoding::null)
        {
            // ...and it is different from currently used encoding...
            encoding new_encoding = adjust_meta_encoding(meta_encoding, str.encoding);
            if(new_encoding != str.encoding)
            {
                // ...reparse with the new encoding.
                gumbo_destroy_output(&kGumboDefaultOptions, output);
                assign_source(m_text, str, new_encoding);
                output = gumbo_parse_with_options(&kGumboDefaultOptions, m_text.data(), m_text.size());
            }
        }

        return output;
    }

    std::shared_ptr<element> document::create_gumbo_element(void* gnode, bool& parseTextNode, const std::string* source)
    {
        auto* node = static_cast<GumboNode*>(gnode);

        string_map      attrs;
        GumboAttribute* attr = nullptr;
        for(unsigned int i = 0; i < node->v.element.attributes.length; i++)
        {
            attr              = static_cast<GumboAttribute*>(node->v.element.attributes.data[i]);
            attrs[attr->name] = attr->value;
        }

        element::ptr ret;
        const char*  tag = gumbo_normalized_tagname(node->v.element.tag);
        if(tag[0])
        {
            ret = create_element(tag, attrs);
        } else
        {
            if(node->v.element.original_tag.data && node->v.element.original_tag.length)
            {
                std::string str;
                gumbo_tag_from_original_text(&node->v.element.original_tag);
                str.append(node->v.element.original_tag.data, node->v.element.original_tag.length);
                ret = create_element(str.c_str(), attrs);
            }
        }
        if(!strcmp(tag, "script"))
        {
            parseTextNode = false;
        }
        if(ret && source && node->v.element.tag == GUMBO_TAG_SVG)
        {
            ret->set_svg_source(get_source_text(node, *source));
        }
        return ret;
    }

    void document::append_node_to_parent(void* gnode, element& parent, bool parseTextNode, const std::string* source)
    {
        auto* node = static_cast<GumboNode*>(gnode);
        switch(node->type)
        {
        case GUMBO_NODE_ELEMENT:
            {
                element::ptr ret = create_gumbo_element(node, parseTextNode, source);
                if(ret)
                {
                    ret->m_children.reserve(node->v.element.children.length);
                    for(unsigned int i = 0; i < node->v.element.children.length; i++)
                    {
                        append_node_to_parent(node->v.element.children.data[i], *ret, parseTextNode, source);
                    }
                    parent.appendChild(ret);
                }
            }
            break;
        case GUMBO_NODE_TEXT:
            {
                if(!parseTextNode)
                {
                    parent.appendChild(std::make_shared<el_text>(node->v.text.text, shared_from_this()));
                } else
                {
                    bool first_word = true;
                    m_container->split_text(
                        node->v.text.text,
                        [this, &parent, &first_word](const char* text) {
                            parent.appendChild(std::make_shared<el_text>(text, shared_from_this(), !first_word));
                            first_word = false;
                        },
                        [this, &parent](const char* text) {
                            parent.appendChild(std::make_shared<el_space>(text, shared_from_this()));
                        });
                }
            }
            break;
        case GUMBO_NODE_CDATA:
            {
                element::ptr ret = std::make_shared<el_cdata>(shared_from_this());
                ret->set_data(node->v.text.text);
                parent.appendChild(ret);
            }
            break;
        case GUMBO_NODE_COMMENT:
            {
                element::ptr ret = std::make_shared<el_comment>(shared_from_this());
                ret->set_data(node->v.text.text);
                parent.appendChild(ret);
            }
            break;
        case GUMBO_NODE_WHITESPACE:
            {
                std::string str = node->v.text.text;
                for(size_t i = 0; i < str.length(); i++)
                {
                    parent.appendChild(std::make_shared<el_space>(str.substr(i, 1).c_str(), shared_from_this()));
                }
            }
            break;
        default:
            break;
        }
    }

    void document::create_node(void* gnode, elements_list& elements, bool parseTextNode, bool process_root,
                               const std::string* source)
    {
        auto* node = static_cast<GumboNode*>(gnode);
        switch(node->type)
        {
        case GUMBO_NODE_ELEMENT:
            {
                if(process_root)
                {
                    element::ptr ret = create_gumbo_element(node, parseTextNode, source);
                    if(ret)
                    {
                        ret->m_children.reserve(node->v.element.children.length);
                        for(unsigned int i = 0; i < node->v.element.children.length; i++)
                        {
                            append_node_to_parent(node->v.element.children.data[i], *ret, parseTextNode, source);
                        }
                        elements.push_back(std::move(ret));
                    }
                } else
                {
                    for(unsigned int i = 0; i < node->v.element.children.length; i++)
                    {
                        create_node(static_cast<GumboNode*>(node->v.element.children.data[i]), elements, parseTextNode,
                                    true, source);
                    }
                }
            }
            break;
        case GUMBO_NODE_TEXT:
            {
                if(!parseTextNode)
                {
                    elements.push_back(std::make_shared<el_text>(node->v.text.text, shared_from_this()));
                } else
                {
                    bool first_word = true;
                    m_container->split_text(
                        node->v.text.text,
                        [this, &elements, &first_word](const char* text) {
                            elements.push_back(std::make_shared<el_text>(text, shared_from_this(), !first_word));
                            first_word = false;
                        },
                        [this, &elements](const char* text) {
                            elements.push_back(std::make_shared<el_space>(text, shared_from_this()));
                        });
                }
            }
            break;
        case GUMBO_NODE_CDATA:
            {
                element::ptr ret = std::make_shared<el_cdata>(shared_from_this());
                ret->set_data(node->v.text.text);
                elements.push_back(ret);
            }
            break;
        case GUMBO_NODE_COMMENT:
            {
                element::ptr ret = std::make_shared<el_comment>(shared_from_this());
                ret->set_data(node->v.text.text);
                elements.push_back(ret);
            }
            break;
        case GUMBO_NODE_WHITESPACE:
            {
                std::string str = node->v.text.text;
                for(size_t i = 0; i < str.length(); i++)
                {
                    elements.push_back(std::make_shared<el_space>(str.substr(i, 1).c_str(), shared_from_this()));
                }
            }
            break;
        default:
            break;
        }
    }

    element::ptr document::create_element(const char* tag_name, const string_map& attributes)
    {
        element::ptr  newTag;
        document::ptr this_doc = shared_from_this();
        if(m_container)
        {
            newTag = m_container->create_element(tag_name, attributes, this_doc);
        }
        if(!newTag)
        {
            if(!strcmp(tag_name, "br"))
            {
                newTag = std::make_shared<el_break>(this_doc);
            } else if(!strcmp(tag_name, "p"))
            {
                newTag = std::make_shared<el_para>(this_doc);
            } else if(!strcmp(tag_name, "img"))
            {
                newTag = std::make_shared<el_image>(this_doc);
            } else if(!strcmp(tag_name, "svg"))
            {
                newTag = std::make_shared<el_svg>(this_doc);
            } else if(!strcmp(tag_name, "canvas"))
            {
                newTag = std::make_shared<el_canvas>(this_doc);
            } else if(!strcmp(tag_name, "iframe"))
            {
                newTag = std::make_shared<el_iframe>(this_doc);
            } else if(!strcmp(tag_name, "table"))
            {
                newTag = std::make_shared<el_table>(this_doc);
            } else if(!strcmp(tag_name, "td") || !strcmp(tag_name, "th"))
            {
                newTag = std::make_shared<el_td>(this_doc);
            } else if(!strcmp(tag_name, "link"))
            {
                newTag = std::make_shared<el_link>(this_doc);
            } else if(!strcmp(tag_name, "title"))
            {
                newTag = std::make_shared<el_title>(this_doc);
            } else if(!strcmp(tag_name, "a"))
            {
                newTag = std::make_shared<el_anchor>(this_doc);
            } else if(!strcmp(tag_name, "tr"))
            {
                newTag = std::make_shared<el_tr>(this_doc);
            } else if(!strcmp(tag_name, "style"))
            {
                newTag = std::make_shared<el_style>(this_doc);
            } else if(!strcmp(tag_name, "base"))
            {
                newTag = std::make_shared<el_base>(this_doc);
            } else if(!strcmp(tag_name, "body"))
            {
                newTag = std::make_shared<el_body>(this_doc);
            } else if(!strcmp(tag_name, "div"))
            {
                newTag = std::make_shared<el_div>(this_doc);
            } else if(!strcmp(tag_name, "details"))
            {
                newTag = std::make_shared<el_details>(this_doc);
            } else if(!strcmp(tag_name, "summary"))
            {
                newTag = std::make_shared<el_summary>(this_doc);
            } else if(!strcmp(tag_name, "script"))
            {
                newTag = std::make_shared<el_script>(this_doc);
            } else if(!strcmp(tag_name, "font"))
            {
                newTag = std::make_shared<el_font>(this_doc);
            } else if(!strcmp(tag_name, "form"))
            {
                newTag = std::make_shared<el_form>(this_doc);
            } else if(!strcmp(tag_name, "input"))
            {
                newTag = std::make_shared<el_input>(this_doc);
            } else if(!strcmp(tag_name, "textarea"))
            {
                newTag = std::make_shared<el_textarea>(this_doc);
            } else if(!strcmp(tag_name, "select"))
            {
                newTag = std::make_shared<el_select>(this_doc);
            } else if(!strcmp(tag_name, "option"))
            {
                newTag = std::make_shared<el_option>(this_doc);
            } else if(!strcmp(tag_name, "optgroup"))
            {
                newTag = std::make_shared<el_optgroup>(this_doc);
            } else if(!strcmp(tag_name, "label"))
            {
                newTag = std::make_shared<el_label>(this_doc);
            } else if(!strcmp(tag_name, "button"))
            {
                newTag = std::make_shared<el_button>(this_doc);
            } else
            {
                newTag = std::make_shared<html_tag>(this_doc);
            }
        }

        if(newTag)
        {
            newTag->set_tagName(tag_name);
            for(const auto& attribute : attributes)
            {
                newTag->set_attr(attribute.first.c_str(), attribute.second.c_str());
            }
        }

        return newTag;
    }

    uint_ptr document::add_font(const font_description& descr, font_metrics* fm)
    {
        // A new font does not invalidate the cached intrinsic sizes: the metrics are copied into the
        // computed styles when they are computed, so an already styled document keeps its metrics.
        uint_ptr ret = 0;

        std::string key = descr.hash();

        if(m_fonts.find(key) == m_fonts.end())
        {
            font_item fi = {0, {}};

            fi.font      = m_container->create_font(descr, this, &fi.metrics);
            m_fonts[key] = fi;
            ret          = fi.font;
            if(fm)
            {
                *fm = fi.metrics;
            }
        }
        return ret;
    }

    uint_ptr document::get_font(const font_description& descr, font_metrics* fm)
    {
        if(descr.size == 0_px)
        {
            return 0;
        }

        auto key = descr.hash();

        auto el = m_fonts.find(key);

        if(el != m_fonts.end())
        {
            if(fm)
            {
                *fm = el->second.metrics;
            }
            return el->second.font;
        }
        return add_font(descr, fm);
    }

    pixel_t document::render(pixel_t max_width, render_type rt)
    {
        if(rt != render_fixed_only)
        {
            m_render_width = max_width;
        }
        position viewport;
        m_container->get_viewport(viewport);
        pixel_t ret = 0_px;
        if(m_root && m_root_render)
        {
            LITEHTML_PERF_SCOPE("document::render");
            containing_block_context cb_context;
            cb_context.width         = max_width;
            cb_context.width.type    = containing_block_context::cbc_value_type_absolute;
            cb_context.height        = viewport.height;
            cb_context.height.type   = containing_block_context::cbc_value_type_absolute;
            cb_context.quirks_height = cb_context.height;
            cb_context.render_width  = cb_context.width;

            // Only documents that applied a transform carry a translation in m_pos.
            if(m_translations_applied)
            {
                m_root_render->reset_translations();
                m_translations_applied = false;
            }
            if(!m_intrinsic_sizes_valid)
            {
                LITEHTML_PERF_SCOPE("render: intrinsic sizes");
                m_has_transforms  = false;
                m_has_fixed_boxes = false;
                m_root_render->update_intrinsic_size();
                m_intrinsic_sizes_valid = true;
            }
            ++m_layout_generation;

            if(rt == render_fixed_only)
            {
                m_fixed_boxes.clear();
                m_root_render->render_positioned(rt);
                m_root_render->apply_translations(rt);
                m_root_render->calc_bounds();
                m_translations_applied = m_has_transforms;
            } else
            {
                {
                    LITEHTML_PERF_SCOPE("render: layout");
                    ret = m_root_render->render(0_px, 0_px, cb_context, nullptr);
                    m_root_render->ensure_layout_tree();
                }
                m_fixed_boxes.clear();
                {
                    LITEHTML_PERF_SCOPE("render: positioned");
                    m_root_render->render_positioned(rt);
                }
                {
                    LITEHTML_PERF_SCOPE("render: bounds");
                    m_size.width  = 0;
                    m_size.height = 0;
                    m_root_render->finalize_layout(m_size, rt);
                }
                m_translations_applied = m_has_transforms;
            }
        } else if(rt != render_fixed_only)
        {
            m_size = {};
            m_fixed_boxes.clear();
        }

        // Only a complete render with a valid intrinsic size cache is a reusable state for
        // render_if_needed(); a table may have invalidated the cache while it was laid out.
        m_last_render.valid =
            rt == render_all && m_root != nullptr && m_root_render != nullptr && m_intrinsic_sizes_valid;
        m_last_render.width           = max_width;
        m_last_render.viewport_height = viewport.height;
        m_last_render.generation      = m_state_generation;
        m_last_render.result          = ret;
        return ret;
    }

    pixel_t document::render_if_needed(pixel_t max_width, render_type rt)
    {
        position viewport;
        m_container->get_viewport(viewport);
        if(rt == render_all && m_last_render.valid && m_last_render.width == max_width &&
           m_last_render.viewport_height == viewport.height && m_last_render.generation == m_state_generation)
        {
            return m_last_render.result;
        }
        return render(max_width, rt);
    }

    void document::ensure_layout()
    {
        if(!m_root || !m_root_render || !m_container)
        {
            return;
        }
        if(m_render_width)
        {
            render_if_needed(*m_render_width);
        } else
        {
            // Before the first render use the viewport width, like an application's initial layout.
            position viewport;
            m_container->get_viewport(viewport);
            render_if_needed(viewport.width);
        }
    }

    void document::note_layout_features(const css_properties& style)
    {
        m_has_transforms  = m_has_transforms || !style.get_transform().empty();
        m_has_fixed_boxes = m_has_fixed_boxes || style.get_position() == element_position_fixed;
    }

    void document::invalidate_layout_cache()
    {
        m_intrinsic_sizes_valid = false;
        m_last_render.valid     = false;
        ++m_state_generation;
    }

    void document::draw(uint_ptr hdc, pixel_t x, pixel_t y, const position* clip)
    {
        if((clip && clip->empty()) || !m_root || !m_root_render)
        {
            return;
        }

        // The root always establishes a stacking context; wrap its whole painting (including
        // its own background) into the opacity and mask layers when it has them.
        const float root_opacity = m_root->css().get_opacity();
        const bool  layer        = root_opacity < 1.0f;
        const mask& root_mask    = m_root->css().get_mask();
        const bool  masked       = !root_mask.is_empty();
        if(layer)
        {
            m_container->push_opacity(hdc, root_opacity);
        }
        if(masked)
        {
            std::vector<mask_layer> layers;
            position                pos  = m_root_render->pos();
            pos.x                       += x;
            pos.y                       += y;
            root_mask.get_layers(pos, m_root.get(), m_root_render, layers);
            m_container->push_mask(hdc, layers);
        }
        m_root->draw(hdc, x, y, clip, nullptr, m_root_render);
        m_root->draw_outline(hdc, x, y, clip, nullptr, m_root_render);
        m_root_render->draw_stacking_context(hdc, x, y, clip, true, nullptr, nullptr);
        draw_scrollbars(hdc, x, y, clip);
        if(masked)
        {
            m_container->pop_mask(hdc);
        }
        if(layer)
        {
            m_container->pop_opacity(hdc);
        }
    }

    pixel_t document::to_pixels(const css_length& val, const font_metrics& metrics, pixel_t size) const
    {
        if(val.is_predefined())
        {
            return 0_px;
        }
        if(val.is_expression())
        {
            auto resolved = val;
            resolved.resolve_units(
                [&](float value, css_units unit) { return to_pixels(css_length(value, unit), metrics, size).value(); });
            return resolved.calc_percent(size);
        }
        pixel_t ret;
        switch(val.units())
        {
        case css_units_percentage:
            ret = val.calc_percent(size);
            break;
        case css_units_em:
            ret = metrics.font_size * val.val();
            break;

        // https://drafts.csswg.org/css-values-4/#absolute-lengths
        case css_units_pt:
            ret = m_container->pt_to_px(val.val());
            break;
        case css_units_in:
            ret = m_container->pt_to_px(val.val() * 72); // 1in = 72pt
            break;
        case css_units_pc:
            ret = m_container->pt_to_px(val.val() * 12); // 1pc = (1/6)in = 12pt
            break;
        case css_units_cm:
            ret = m_container->pt_to_px(val.val() * 72 / 2.54f); // 1cm = (1/2.54)in = (72/2.54)pt
            break;
        case css_units_mm:
            ret = m_container->pt_to_px(val.val() * 72 / 2.54f / 10);
            break;

        case css_units_vw:
            ret = pixel_t(m_media.width.value() * val.val() / 100.0f);
            break;
        case css_units_vh:
            ret = pixel_t(m_media.height.value() * val.val() / 100.0f);
            break;
        case css_units_vmin:
            ret = pixel_t(std::min(m_media.height.value(), m_media.width.value()) * val.val() / 100.0f);
            break;
        case css_units_vmax:
            ret = pixel_t(std::max(m_media.height.value(), m_media.width.value()) * val.val() / 100.0f);
            break;
        case css_units_rem:
            ret = pixel_t(m_root->css().get_font_size().value() * val.val());
            break;
        case css_units_ex:
            ret = pixel_t(metrics.x_height.value() * val.val());
            break;
        case css_units_ch:
            ret = pixel_t(metrics.ch_width.value() * val.val());
            break;
        case css_units_lh:
            {
                const auto line_height = metrics.line_height > 0_px ? metrics.line_height : metrics.font_size;
                ret                    = pixel_t(line_height.value() * val.val());
                break;
            }
        case css_units_rlh:
            {
                const auto root_metrics = m_root ? m_root->css().get_font_metrics() : metrics;
                const auto line_height =
                    root_metrics.line_height > 0_px ? root_metrics.line_height : root_metrics.font_size;
                ret = pixel_t(line_height.value() * val.val());
                break;
            }
        default:
            ret = pixel_t(val.val());
            break;
        }
        return ret;
    }

    void document::cvt_units(css_length& val, const font_metrics& metrics, pixel_t size) const
    {
        if(const auto* argument = val.fit_content_argument())
        {
            auto resolved = *argument;
            cvt_units(resolved, metrics, size);
            val.set_fit_content(resolved);
            return;
        }
        if(val.is_predefined())
        {
            return;
        }
        if(val.is_expression())
        {
            val.resolve_units(
                [&](float value, css_units unit) { return to_pixels(css_length(value, unit), metrics, size).value(); });
            return;
        }
        if(val.units() != css_units_percentage)
        {
            val.set_value(static_cast<float>(to_pixels(val, metrics, size)), css_units_px);
        }
    }

    pixel_t document::width() const
    {
        return m_size.width;
    }

    pixel_t document::height() const
    {
        return m_size.height;
    }

    void document::add_stylesheet(const char* str, const char* baseurl, const char* media, const char* url)
    {
        if(str && str[0])
        {
            m_css.emplace_back(str, baseurl, media, url);
        }
    }

    namespace
    {
        // Pre-order walk over the text elements of the tree (words and spaces).
        template <class Function>
        bool walk_text_elements(const std::shared_ptr<litehtml::element>& el, Function&& process)
        {
            if(el->is_text())
            {
                if(!process(el))
                {
                    return false;
                }
            }
            for(const auto& child : el->children())
            {
                if(!walk_text_elements(child, process))
                {
                    return false;
                }
            }
            return true;
        }

        bool is_block_boundary(style_display display)
        {
            return is_one_of(display, display_block, display_list_item, display_table, display_table_cell,
                             display_table_caption, display_flex, display_grid);
        }

        const litehtml::element* block_ancestor(litehtml::element* el)
        {
            while(el)
            {
                if(is_block_boundary(el->css().get_display()))
                {
                    return el;
                }
                el = el->parent().get();
            }
            return nullptr;
        }
    } // namespace

    bool document::is_selectable_word(const std::shared_ptr<element>& el)
    {
        return el && el->is_text() && !el->is_space() && !el->is_break();
    }

    void document::collect_text_elements(const std::shared_ptr<element>&        root,
                                         std::vector<std::shared_ptr<element>>& texts) const
    {
        if(!root)
        {
            return;
        }
        walk_text_elements(root, [&texts](const std::shared_ptr<element>& el) {
            if(!el->is_break())
            {
                texts.push_back(el);
            }
            return true;
        });
    }

    void document::collect_words(const std::shared_ptr<element>&                             root,
                                 const std::function<bool(const std::shared_ptr<element>&)>& process) const
    {
        if(!root)
        {
            return;
        }
        walk_text_elements(root, [&process](const std::shared_ptr<element>& el) {
            if(!is_selectable_word(el))
            {
                return true;
            }
            const auto render = el->get_render_item();
            if(!render || !render->is_visible())
            {
                return true;
            }
            return process(el);
        });
    }

    std::shared_ptr<render_item> document::text_part_at(const std::shared_ptr<element>& parent, pixel_t x,
                                                        pixel_t y) const
    {
        std::shared_ptr<render_item> result;
        if(!parent)
        {
            return result;
        }
        parent->run_on_renderers([&result, x, y](const std::shared_ptr<render_item>& render) {
            // A child's box is relative to its parent's border box, the same space draw_children()
            // paints in. Resolve the parent origin once instead of walking the ancestors per word.
            const position origin = render->get_placement();
            for(const auto& child : render->children())
            {
                if(child->src_el()->is_text() && child->is_visible())
                {
                    const position child_pos = child->pos();
                    const position box(origin.x + child_pos.x, origin.y + child_pos.y, child_pos.width,
                                       child_pos.height);
                    if(box.is_point_inside(x, y))
                    {
                        result = child;
                    }
                }
            }
            return true;
        });
        return result;
    }

    std::shared_ptr<element> document::adjacent_word(const std::shared_ptr<element>& el, bool forward) const
    {
        std::shared_ptr<element> result;
        if(forward)
        {
            bool passed = false;
            collect_words(m_root, [&result, &passed, &el](const std::shared_ptr<element>& word) {
                if(passed)
                {
                    result = word;
                    return false;
                }
                if(word == el)
                {
                    passed = true;
                }
                return true;
            });
        } else
        {
            std::shared_ptr<element> previous;
            collect_words(m_root, [&result, &previous, &el](const std::shared_ptr<element>& word) {
                if(word == el)
                {
                    result = previous;
                    return false;
                }
                previous = word;
                return true;
            });
        }
        return result;
    }

    std::shared_ptr<element> document::word_at(pixel_t x, pixel_t y, const std::shared_ptr<element>& over_el) const
    {
        const auto part = text_part_at(over_el, x, y);
        if(!part)
        {
            return nullptr;
        }
        auto text_el = part->src_el();
        if(is_selectable_word(text_el))
        {
            return text_el;
        }
        if(text_el->is_space())
        {
            auto previous = adjacent_word(text_el, false);
            auto next     = adjacent_word(text_el, true);
            if(!previous)
            {
                return next;
            }
            if(!next)
            {
                return previous;
            }
            const position pos      = part->get_placement();
            const pixel_t  midpoint = pos.x + pos.width / 2;
            return x < midpoint ? previous : next;
        }
        return nullptr;
    }

    void document::collect_selection_styles(const css& stylesheet)
    {
        for(const auto& sel : stylesheet.selectors())
        {
            if(is_universal_selection_selector(*sel))
            {
                m_selection_selectors.push_back(sel);
            }
        }
    }

    void document::rebuild_selection_style()
    {
        m_selection_style.clear();
        for(const auto& sel : m_selection_selectors)
        {
            if(sel->is_media_valid())
            {
                m_selection_style.combine(*sel->m_style, is_selection_property);
            }
        }
    }

    void document::redraw_element(const std::shared_ptr<element>&             el,
                                  const std::function<void(const position&)>& redraw_box) const
    {
        if(!redraw_box || !el)
        {
            return;
        }
        el->run_on_renderers([&redraw_box](const std::shared_ptr<render_item>& render) {
            if(render->is_visible())
            {
                redraw_box(render->get_placement());
            }
            return true;
        });
    }

    bool document::set_selection_range(const std::vector<std::shared_ptr<element>>& texts, size_t first, size_t last,
                                       const std::function<void(const position&)>& redraw_box)
    {
        std::unordered_set<const element*> selected;
        if(first <= last && last < texts.size())
        {
            selected.reserve(last - first + 1);
            for(size_t i = first; i <= last; i++)
            {
                selected.insert(texts[i].get());
            }
        }
        if(selected == m_selected_text)
        {
            return false;
        }
        for(const auto& el : texts)
        {
            const bool was = m_selected_text.count(el.get()) != 0;
            const bool now = selected.count(el.get()) != 0;
            if(was != now)
            {
                redraw_element(el, redraw_box);
            }
        }
        m_selected_text = std::move(selected);
        return true;
    }

    bool document::update_selection_range(const std::shared_ptr<element>& word, const std::shared_ptr<element>& anchor,
                                          const std::function<void(const position&)>& redraw_box)
    {
        if(!m_allow_selection || !word || !anchor)
        {
            return false;
        }

        std::vector<std::shared_ptr<element>> texts;
        collect_text_elements(m_root, texts);

        const auto ia = std::find(texts.begin(), texts.end(), anchor);
        const auto ib = std::find(texts.begin(), texts.end(), word);
        if(ia == texts.end() || ib == texts.end())
        {
            return false;
        }

        auto first = static_cast<size_t>(std::distance(texts.begin(), ia));
        auto last  = static_cast<size_t>(std::distance(texts.begin(), ib));
        if(first > last)
        {
            std::swap(first, last);
        }
        if(!set_selection_range(texts, first, last, redraw_box))
        {
            return false;
        }

        m_sel_start = texts[first];
        m_sel_end   = texts[last];
        if(m_container)
        {
            m_container->on_selection_change();
        }
        return true;
    }

    bool document::clear_selection(const std::function<void(const position&)>& redraw_box)
    {
        if(m_selected_text.empty() && m_sel_start.expired() && m_sel_end.expired())
        {
            return false;
        }

        std::vector<std::shared_ptr<element>> texts;
        collect_text_elements(m_root, texts);
        for(const auto& el : texts)
        {
            if(m_selected_text.count(el.get()) != 0)
            {
                redraw_element(el, redraw_box);
            }
        }

        m_selected_text.clear();
        m_sel_start.reset();
        m_sel_end.reset();
        m_sel_anchor.reset();
        if(m_container)
        {
            m_container->on_selection_change();
        }
        return true;
    }

    void document::allow_selection(bool allow)
    {
        if(m_allow_selection == allow)
        {
            return;
        }
        m_allow_selection = allow;
        if(!allow)
        {
            m_sel_gesture = false;
            clear_selection(nullptr);
        }
    }

    bool document::select_all_text(const std::function<void(const position&)>& redraw_box)
    {
        if(!m_allow_selection)
        {
            return false;
        }

        std::vector<std::shared_ptr<element>> texts;
        collect_text_elements(m_root, texts);

        size_t first = texts.size();
        size_t last  = 0;
        bool   found = false;
        for(size_t i = 0; i < texts.size(); i++)
        {
            if(!is_selectable_word(texts[i]))
            {
                continue;
            }
            const auto render = texts[i]->get_render_item();
            if(!render || !render->is_visible())
            {
                continue;
            }
            if(!found)
            {
                first = i;
                found = true;
            }
            last = i;
        }

        if(!found)
        {
            return clear_selection(redraw_box);
        }
        if(!set_selection_range(texts, first, last, redraw_box))
        {
            return false;
        }

        m_sel_start = texts[first];
        m_sel_end   = texts[last];
        if(m_container)
        {
            m_container->on_selection_change();
        }
        if(redraw_box)
        {
            position viewport(0_px, 0_px, m_size.width, m_size.height);
            if(m_container)
            {
                m_container->get_viewport(viewport);
            }
            redraw_box(position(0_px, 0_px, std::max(m_size.width, viewport.right()),
                                std::max(m_size.height, viewport.bottom())));
        }
        return true;
    }

    bool document::is_selected(const element* el) const
    {
        return el && m_selected_text.count(el) != 0;
    }

    std::string document::get_selection() const
    {
        std::string text;

        const auto start = m_sel_start.lock();
        const auto end   = m_sel_end.lock();
        if(!start || !end || m_selected_text.empty() || m_selected_text.count(start.get()) == 0 ||
           m_selected_text.count(end.get()) == 0)
        {
            return text;
        }

        bool           started    = false;
        bool           done       = false;
        const element* last_block = nullptr;

        std::function<void(const std::shared_ptr<element>&)> walk;
        walk = [&](const std::shared_ptr<element>& el) {
            if(done)
            {
                return;
            }
            if(el == start)
            {
                started = true;
            }
            if(started)
            {
                if(el->is_break())
                {
                    const auto render = el->get_render_item();
                    if(render && render->is_visible() && !text.empty() && text.back() != '\n')
                    {
                        text += '\n';
                    }
                } else
                {
                    const std::string* rendered = el->rendered_text();
                    if(rendered && m_selected_text.count(el.get()) != 0)
                    {
                        const auto render = el->get_render_item();
                        if(render && render->is_visible())
                        {
                            const element* block = block_ancestor(el.get());
                            if(!text.empty() && block != last_block && text.back() != '\n')
                            {
                                text += '\n';
                            }
                            text       += *rendered;
                            last_block  = block;
                        }
                    }
                }
                if(el == end)
                {
                    done = true;
                    return;
                }
            }
            for(const auto& child : el->children())
            {
                walk(child);
                if(done)
                {
                    return;
                }
            }
        };
        walk(m_root);

        return text;
    }

    void document::update_tooltip_state(const element::ptr& over_el)
    {
        element::ptr tooltip_el;
        std::string  tooltip_text;
        // The title attribute is inherited from the nearest ancestor that has it; an empty title
        // value cancels the inherited advisory information.
        for(auto el = over_el; el; el = el->parent())
        {
            if(const char* title = el->get_attr("title"))
            {
                if(*title)
                {
                    tooltip_el   = el;
                    tooltip_text = title;
                }
                break;
            }
        }

        if(tooltip_el == m_tooltip_element)
        {
            return;
        }

        position viewport;
        m_container->get_viewport(viewport);
        const auto client_box = [&viewport](const element::ptr& el) {
            position box  = el->get_placement();
            box.x        -= viewport.x;
            box.y        -= viewport.y;
            return box;
        };

        if(m_tooltip_element)
        {
            m_container->close_tooltip(m_tooltip_element, client_box(m_tooltip_element), m_tooltip_text);
        }
        m_tooltip_element = tooltip_el;
        m_tooltip_text    = tooltip_text;
        if(m_tooltip_element)
        {
            m_container->show_tooltip(m_tooltip_element, client_box(m_tooltip_element), m_tooltip_text);
        }
    }

    bool document::on_mouse_over(pixel_t x, pixel_t y, pixel_t client_x, pixel_t client_y,
                                 mouse_modifiers /*modifiers*/, const std::function<void(const position&)>& redraw_box)
    {
        if(!m_root || !m_root_render)
        {
            return false;
        }

        // A thumb drag captures the pointer: the hover state and the text selection stay frozen
        // while the drag scrolls the container.
        if(m_thumb_dragging)
        {
            const bool scrolled = update_scrollbar_drag(x, y, redraw_box);
            m_container->set_cursor("default");
            return scrolled;
        }

        element::ptr over_el = m_root_render->get_element_by_point(x, y, client_x, client_y, x, y, nullptr);

        bool state_was_changed = false;

        const scrollbar_hit scrollbar          = scrollbar_hit_test(x, y, client_x, client_y);
        bool                scrollbars_changed = update_scrollbar_state(scrollbar, redraw_box);

        if(over_el != m_over_element)
        {
            if(m_over_element)
            {
                if(m_over_element->on_mouse_leave())
                {
                    m_container->on_mouse_event(m_over_element, mouse_event_leave);
                    state_was_changed = true;
                }
            }
            m_over_element = over_el;
        }

        // The scrollbar strips never show the tooltip of the element underneath them.
        update_tooltip_state(scrollbar.on_strip ? nullptr : over_el);

        std::string cursor;

        if(m_over_element)
        {
            if(m_over_element->on_mouse_over())
            {
                state_was_changed = true;
            }
            cursor = m_over_element->css().get_cursor();
        }

        // Text under the cursor shows the text cursor unless a CSS cursor was set (links keep pointer).
        bool selection_changed = false;
        if(m_allow_selection && (cursor.empty() || cursor == "auto") && text_part_at(m_over_element, x, y))
        {
            cursor = "text";
        }

        if(m_allow_selection && m_sel_gesture)
        {
            const auto anchor = m_sel_anchor.lock();
            const auto word   = word_at(x, y, m_over_element);
            if(anchor && word)
            {
                selection_changed = update_selection_range(word, anchor, redraw_box);
            }
        }

        if(scrollbar.on_strip)
        {
            // The scrollbar never shows the text or link cursor.
            cursor = "default";
        }

        m_container->set_cursor(cursor.c_str());

        if(state_was_changed || scrollbars_changed)
        {
            if(state_was_changed)
            {
                m_container->on_mouse_event(m_over_element, mouse_event_enter);
            }
            return update_styles(redraw_box) || selection_changed || scrollbars_changed;
        }
        return selection_changed;
    }

    namespace
    {
        // Converts a rectangle of the render item's parent coordinate space into document
        // coordinates, applying the containing ancestors' scroll offsets like draw_children().
        litehtml::position to_document_position(litehtml::render_item& ri, const litehtml::position& box)
        {
            const litehtml::position placement  = ri.get_placement();
            litehtml::position       ret        = box;
            ret.x                              += placement.x - ri.pos().x;
            ret.y                               += placement.y - ri.pos().y;
            return ret;
        }

        // Builds the clip chain for an element's overlay scrollbars in hdc coordinates. The walk
        // from the root to the element mirrors draw_children() so positioned elements inherit the
        // same containing-block clipping boundaries as their content.
        const litehtml::clipping* build_scrollbar_clipping(litehtml::render_item& target, litehtml::pixel_t x,
                                                           litehtml::pixel_t y, const litehtml::position* clip,
                                                           std::vector<litehtml::clipping>& storage)
        {
            std::vector<litehtml::render_item*> path;
            for(auto current = &target; current; current = current->parent().get())
            {
                path.push_back(current);
            }
            std::reverse(path.begin(), path.end());

            storage.clear();
            storage.reserve(path.size() + 1);
            const litehtml::clipping* base = nullptr;
            if(clip)
            {
                storage.emplace_back(*clip, litehtml::border_radiuses{}, nullptr, true, true, 0);
                base = &storage.back();
            }

            const litehtml::clipping* chain_cur   = base;
            const litehtml::clipping* chain_abs   = base;
            const litehtml::clipping* chain_fixed = base;

            for(size_t i = 0; i + 1 < path.size(); ++i)
            {
                auto*                   item      = path[i];
                const auto              placement = item->get_placement();
                const litehtml::pixel_t origin_x  = placement.x - item->pos().x + x;
                const litehtml::pixel_t origin_y  = placement.y - item->pos().y + y;

                const litehtml::clipping* child_cur = chain_cur;
                if(item->clips_overflow_x() || item->clips_overflow_y())
                {
                    storage.emplace_back();
                    child_cur = item->make_children_clipping(origin_x, origin_y, chain_cur, storage.back());
                }
                const litehtml::clipping* child_abs   = item->children_abs_clipping(child_cur, chain_abs);
                const litehtml::clipping* child_fixed = item->has_transform() ? child_cur : chain_fixed;

                auto*                     child          = path[i + 1];
                const auto                child_pos      = child->css().get_position();
                const bool                viewport_fixed = child->is_viewport_fixed();
                const litehtml::clipping* draw_clipping =
                    child_pos == litehtml::element_position_fixed
                        ? (viewport_fixed ? base : child_fixed)
                        : (child_pos == litehtml::element_position_absolute ? child_abs : child_cur);
                chain_cur   = viewport_fixed ? base : draw_clipping;
                chain_abs   = viewport_fixed ? base : child_abs;
                chain_fixed = child_fixed;
            }

            auto*                   target_item = path.back();
            const auto              placement   = target_item->get_placement();
            const litehtml::pixel_t origin_x    = placement.x - target_item->pos().x + x;
            const litehtml::pixel_t origin_y    = placement.y - target_item->pos().y + y;
            if(target_item->clips_overflow_x() || target_item->clips_overflow_y())
            {
                storage.emplace_back();
                return target_item->make_children_clipping(origin_x, origin_y, chain_cur, storage.back());
            }
            return chain_cur;
        }
    } // namespace

    document::scrollbar_hit document::scrollbar_hit_test(pixel_t x, pixel_t y, pixel_t client_x, pixel_t client_y) const
    {
        scrollbar_hit hit;
        if(!m_root_render)
        {
            return hit;
        }
        // The innermost scroll container under the pointer shows the thin bars.
        hit.el = get_scrollable_element(x, y, client_x, client_y);
        if(!hit.el)
        {
            return hit;
        }
        // The bars of an outer scroll container overlay the content of the inner ones, so walk
        // from the element under the pointer outwards and pick the first strip that contains it.
        for(auto el = hit.el; el; el = el->parent())
        {
            auto ri = el->get_render_item();
            if(!ri)
            {
                continue;
            }
            for(const bool vertical : {true, false})
            {
                if(vertical ? !ri->can_scroll_vertically() : !ri->can_scroll_horizontally())
                {
                    continue;
                }
                position      strip, thumb;
                const pixel_t width = el->css().get_scrollbar_default_width();
                if(ri->get_scrollbar_rect(vertical, width, strip, thumb) &&
                   to_document_position(*ri, strip).is_point_inside(x, y))
                {
                    hit.el       = el;
                    hit.on_strip = true;
                    hit.vertical = vertical;
                    return hit;
                }
            }
        }
        return hit;
    }

    bool document::update_scrollbar_state(const scrollbar_hit&                        hit,
                                          const std::function<void(const position&)>& redraw_box)
    {
        if(hit.el == m_scroll_over_el.lock() && hit.on_strip == m_scrollbar_default &&
           (!hit.on_strip || hit.vertical == m_scrollbar_vertical))
        {
            return false;
        }
        if(auto old = m_scroll_over_el.lock())
        {
            scroll_container_redraw_box(old, redraw_box);
        }
        m_scroll_over_el     = hit.el;
        m_scrollbar_default  = hit.on_strip;
        m_scrollbar_vertical = hit.vertical;
        if(hit.el)
        {
            scroll_container_redraw_box(hit.el, redraw_box);
        }
        return true;
    }

    bool document::start_scrollbar_drag(const scrollbar_hit& hit, pixel_t x, pixel_t y,
                                        const std::function<void(const position&)>& redraw_box)
    {
        auto el = hit.el;
        auto ri = el ? el->get_render_item() : nullptr;
        if(!ri)
        {
            return false;
        }
        position      strip, thumb;
        const pixel_t width = el->css().get_scrollbar_default_width();
        if(!ri->get_scrollbar_rect(hit.vertical, width, strip, thumb))
        {
            return false;
        }
        const position doc_strip = to_document_position(*ri, strip);
        const position doc_thumb = to_document_position(*ri, thumb);

        const pixel_t pos         = hit.vertical ? y : x;
        const pixel_t thumb_start = hit.vertical ? doc_thumb.top() : doc_thumb.left();
        const pixel_t thumb_len   = hit.vertical ? doc_thumb.height : doc_thumb.width;

        if(pos >= thumb_start && pos < thumb_start + thumb_len)
        {
            m_drag_grab_offset = pos - thumb_start;
        } else
        {
            // A press on the track centers the thumb under the pointer before the drag starts.
            const pixel_t track_start = hit.vertical ? doc_strip.top() : doc_strip.left();
            const pixel_t track_len   = hit.vertical ? doc_strip.height : doc_strip.width;
            const pixel_t travel      = std::max(0_px, track_len - thumb_len);
            const pixel_t target      = std::clamp(pos - track_start - thumb_len / 2, 0_px, travel);
            const pixel_t max_scroll =
                hit.vertical ? ri->get_max_v_scroll() : ri->get_max_h_scroll() - ri->get_min_h_scroll();
            const pixel_t new_offset = travel > 0_px ? target / travel * max_scroll : 0_px;
            const pixel_t cur_offset =
                hit.vertical ? ri->get_scroll_top() : ri->get_scroll_left() - ri->get_min_h_scroll();
            const pixel_t delta = new_offset - cur_offset;
            if(delta != 0_px)
            {
                if(hit.vertical)
                {
                    ri->v_scroll(delta);
                } else
                {
                    ri->h_scroll(delta);
                }
                scroll_container_redraw_box(el, redraw_box);
            }
            m_drag_grab_offset = thumb_len / 2;
        }
        m_drag_scroll_el     = el;
        m_drag_vertical      = hit.vertical;
        m_thumb_dragging     = true;
        m_scroll_over_el     = el;
        m_scrollbar_default  = true;
        m_scrollbar_vertical = hit.vertical;
        if(m_container)
        {
            m_container->start_thumb_drag();
        }
        return true;
    }

    bool document::update_scrollbar_drag(pixel_t x, pixel_t y, const std::function<void(const position&)>& redraw_box)
    {
        auto     el = m_drag_scroll_el.lock();
        auto     ri = el ? el->get_render_item() : nullptr;
        position strip, thumb;
        if(!ri || !ri->get_scrollbar_rect(m_drag_vertical, el->css().get_scrollbar_default_width(), strip, thumb))
        {
            stop_scrollbar_drag();
            return false;
        }
        const position doc_strip = to_document_position(*ri, strip);
        const position doc_thumb = to_document_position(*ri, thumb);

        const pixel_t pos         = m_drag_vertical ? y : x;
        const pixel_t track_start = m_drag_vertical ? doc_strip.top() : doc_strip.left();
        const pixel_t track_len   = m_drag_vertical ? doc_strip.height : doc_strip.width;
        const pixel_t thumb_len   = m_drag_vertical ? doc_thumb.height : doc_thumb.width;
        const pixel_t travel      = std::max(0_px, track_len - thumb_len);
        const pixel_t target      = std::clamp(pos - track_start - m_drag_grab_offset, 0_px, travel);
        const pixel_t max_scroll =
            m_drag_vertical ? ri->get_max_v_scroll() : ri->get_max_h_scroll() - ri->get_min_h_scroll();
        const pixel_t new_offset = travel > 0_px ? target / travel * max_scroll : 0_px;
        const pixel_t cur_offset =
            m_drag_vertical ? ri->get_scroll_top() : ri->get_scroll_left() - ri->get_min_h_scroll();
        const pixel_t delta = new_offset - cur_offset;
        if(delta == 0_px)
        {
            return false;
        }
        if(m_drag_vertical)
        {
            ri->v_scroll(delta);
        } else
        {
            ri->h_scroll(delta);
        }
        scroll_container_redraw_box(el, redraw_box);
        return true;
    }

    void document::stop_scrollbar_drag()
    {
        if(!m_thumb_dragging)
        {
            return;
        }
        m_thumb_dragging = false;
        m_drag_scroll_el.reset();
        if(m_container)
        {
            m_container->stop_thumb_drag();
        }
    }

    void document::scroll_container_redraw_box(const std::shared_ptr<element>&             el,
                                               const std::function<void(const position&)>& redraw_box) const
    {
        if(!redraw_box || !el)
        {
            return;
        }
        if(auto ri = el->get_render_item())
        {
            auto box  = el->get_placement();
            box      += ri->get_paddings();
            redraw_box(box);
        }
    }

    void document::draw_scrollbars(uint_ptr hdc, pixel_t x, pixel_t y, const position* clip)
    {
        const element::ptr el = m_thumb_dragging ? m_drag_scroll_el.lock() : m_scroll_over_el.lock();
        if(!el || !m_container)
        {
            return;
        }
        auto ri = el->get_render_item();
        if(!ri)
        {
            return;
        }
        const web_color& track_color = el->css().get_scrollbar_track_color();
        const web_color& thumb_color = el->css().get_scrollbar_thumb_color();

        const auto is_default_bar = [&](bool vertical) {
            return m_thumb_dragging ? m_drag_vertical == vertical
                                    : m_scrollbar_default && m_scrollbar_vertical == vertical;
        };

        // The document clip is in the coordinate space of hdc. Build the ancestor overflow clips
        // on top of it so the bars stay inside every scrollport that clips this element.
        std::vector<clipping> clipping_storage;
        const clipping*       drawing_clip = build_scrollbar_clipping(*ri, x, y, clip, clipping_storage);

        const auto draw_one = [&](bool vertical) {
            const bool    default_bar = is_default_bar(vertical);
            const pixel_t width =
                default_bar ? el->css().get_scrollbar_default_width() : el->css().get_scrollbar_thin_width();
            position strip, thumb;
            if(!ri->get_scrollbar_rect(vertical, width, strip, thumb))
            {
                return;
            }
            const position placement   = ri->get_placement();
            const pixel_t  dx          = placement.x - ri->pos().x + x;
            const pixel_t  dy          = placement.y - ri->pos().y + y;
            strip.x                   += dx;
            strip.y                   += dy;
            thumb.x                   += dx;
            thumb.y                   += dy;
            const scrollbar_type type  = vertical ? (default_bar ? scrollbar_vertical : scrollbar_vertical_thin)
                                                  : (default_bar ? scrollbar_horizontal : scrollbar_horizontal_thin);
            m_container->draw_scrollbar(hdc, type, strip, thumb, track_color, thumb_color, drawing_clip);
        };
        draw_one(true);
        draw_one(false);
    }

    std::shared_ptr<element> document::get_scrollable_ancestor(const std::shared_ptr<element>& el) const
    {
        auto current = el;
        while(current)
        {
            const auto ri = current->get_render_item();
            if(ri && (ri->can_scroll_vertically() || ri->can_scroll_horizontally()))
            {
                return current;
            }
            current = current->parent();
        }
        return nullptr;
    }

    std::shared_ptr<element> document::get_scrollable_element(pixel_t x, pixel_t y, pixel_t client_x,
                                                              pixel_t client_y) const
    {
        element::ptr over_el = m_root_render->get_element_by_point(x, y, client_x, client_y, x, y, nullptr);
        if(!over_el)
        {
            return nullptr;
        }

        return get_scrollable_ancestor(over_el);
    }

    scroll_values document::on_scroll(pixel_t dx, pixel_t dy, pixel_t x, pixel_t y, pixel_t client_x,
                                      pixel_t client_y) const
    {
        if(dy == 0_px && dx == 0_px)
        {
            return {};
        }

        element::ptr scroll_el = get_scrollable_element(x, y, client_x, client_y);
        if(!scroll_el)
        {
            return {};
        }

        const auto scroll_box = [](const element::ptr& el) {
            auto box  = el->get_placement();
            box      += el->get_render_item()->get_paddings();
            return box;
        };

        const auto    ri = scroll_el->get_render_item();
        scroll_values sv;
        if(ri)
        {
            if(ri->is_h_scrollable(dx))
            {
                sv.dx = scroll_el->h_scroll(dx);
            }
            if(ri->is_v_scrollable(dy))
            {
                sv.dy = scroll_el->v_scroll(dy);
            }
        }
        sv.scroll_box              = scroll_box(scroll_el);
        sv.prevent_document_scroll = !scroll_el->in_normal_flow();

        if(!sv.prevent_document_scroll && sv.dx == 0_px && sv.dy == 0_px)
        {
            scroll_el = scroll_el->parent();
            while(scroll_el)
            {
                const auto ri = scroll_el->get_render_item();
                if(ri && (ri->is_h_scrollable(dx) || ri->is_v_scrollable(dy)))
                {
                    sv.dx                      = scroll_el->h_scroll(dx);
                    sv.dy                      = scroll_el->v_scroll(dy);
                    sv.scroll_box              = scroll_box(scroll_el);
                    sv.prevent_document_scroll = !scroll_el->in_normal_flow();
                    if(sv.prevent_document_scroll || sv.dx != 0_px || sv.dy != 0_px)
                    {
                        return sv;
                    }
                }
                scroll_el = scroll_el->parent();
            }
        }

        return sv;
    }

    bool document::scroll(scroll_type type, const std::function<void(const position&)>& redraw_box)
    {
        const auto el = m_current_scroll_el.lock();
        if(!el)
        {
            return false;
        }
        const auto ri = el->get_render_item();
        if(!ri)
        {
            return false;
        }
        // The tracked element may have become hidden or lost its scroll range since it was tracked.
        if(!ri->can_scroll_vertically() && !ri->can_scroll_horizontally())
        {
            return false;
        }

        auto scrollport  = ri->get_placement();
        scrollport      += ri->get_paddings();

        pixel_t dx = 0_px;
        pixel_t dy = 0_px;
        switch(type)
        {
        case scroll_type::up:
            dy = -40_px;
            break;
        case scroll_type::down:
            dy = 40_px;
            break;
        case scroll_type::left:
            dx = -40_px;
            break;
        case scroll_type::right:
            dx = 40_px;
            break;
        case scroll_type::page_up:
            dy = -scrollport.height;
            break;
        case scroll_type::page_down:
            dy = scrollport.height;
            break;
        case scroll_type::home:
            dy = -ri->get_scroll_top();
            break;
        case scroll_type::end:
            dy = ri->get_max_v_scroll() - ri->get_scroll_top();
            break;
        }

        // Only axes with a computed overflow of auto or scroll are keyboard-scrollable, matching
        // the wheel behavior in on_scroll().
        const auto& css     = ri->css();
        pixel_t     moved_x = 0_px;
        pixel_t     moved_y = 0_px;
        if(dx != 0_px && is_one_of(css.get_overflow_x(), overflow_auto, overflow_scroll))
        {
            moved_x = ri->h_scroll(dx);
        }
        if(dy != 0_px && is_one_of(css.get_overflow_y(), overflow_auto, overflow_scroll))
        {
            moved_y = ri->v_scroll(dy);
        }
        if(moved_x == 0_px && moved_y == 0_px)
        {
            return false;
        }
        scroll_container_redraw_box(el, redraw_box);
        return true;
    }

    bool document::on_mouse_leave(const std::function<void(const position&)>& redraw_box)
    {
        if(!m_root || !m_root_render)
        {
            return false;
        }
        if(m_thumb_dragging)
        {
            // The container keeps delivering mouse moves while it has the pointer captured.
            return false;
        }
        update_tooltip_state(nullptr);
        bool changed = false;
        if(auto scroll_el = m_scroll_over_el.lock())
        {
            scroll_container_redraw_box(scroll_el, redraw_box);
            m_scroll_over_el.reset();
            m_scrollbar_default  = false;
            m_scrollbar_vertical = false;
            changed              = true;
        }
        if(m_over_element)
        {
            auto el        = m_over_element;
            m_over_element = nullptr;
            if(el->on_mouse_leave())
            {
                m_container->on_mouse_event(el, mouse_event_leave);
                return update_styles(redraw_box) || changed;
            }
        }
        return changed;
    }

    bool document::on_lbutton_down(pixel_t x, pixel_t y, pixel_t client_x, pixel_t client_y, mouse_modifiers modifiers,
                                   const std::function<void(const position&)>& redraw_box)
    {
        if(!m_root || !m_root_render)
        {
            return false;
        }

        if(m_thumb_dragging)
        {
            // A second press while dragging a thumb is ignored; the drag continues.
            return false;
        }

        // A press hides the tooltip until the pointer moves again.
        update_tooltip_state(nullptr);

        element::ptr over_el = m_root_render->get_element_by_point(x, y, client_x, client_y, x, y, nullptr);

        const scrollbar_hit scrollbar          = scrollbar_hit_test(x, y, client_x, client_y);
        const bool          bar_press          = scrollbar.on_strip;
        bool                scrollbars_changed = update_scrollbar_state(scrollbar, redraw_box);

        // A press on a scrollbar never starts :active, never moves the focus and never starts a
        // text selection.
        m_active_element = bar_press ? nullptr : over_el;

        bool state_was_changed = false;

        if(over_el != m_over_element)
        {
            if(m_over_element)
            {
                if(m_over_element->on_mouse_leave())
                {
                    m_container->on_mouse_event(m_over_element, mouse_event_leave);
                    state_was_changed = true;
                }
            }
            m_over_element = over_el;
            if(m_over_element)
            {
                if(m_over_element->on_mouse_over())
                {
                    state_was_changed = true;
                }
            }
        }

        std::string cursor;

        if(m_over_element)
        {
            if(!bar_press && m_over_element->on_lbutton_down_at(x, y))
            {
                state_was_changed = true;
            }
            cursor = m_over_element->css().get_cursor();
        }

        element::ptr focus_el;
        if(!bar_press)
        {
            for(auto el = over_el; el; el = el->parent())
            {
                if(is_focusable(el))
                {
                    focus_el = el;
                    break;
                }
            }
            if(change_focus(focus_el, false))
            {
                state_was_changed = true;
            }
        }

        // A click inside a scrollable overflow container makes it the keyboard scroll target; a click
        // outside every scrollable container clears it. This runs after the focus change so the click
        // point wins over a focusable ancestor outside the scroll container.
        m_current_scroll_el = m_root_render->get_element_by_point(
            x, y, client_x, client_y, x, y, [](const std::shared_ptr<render_item>& ri) {
                return ri->can_scroll_vertically() || ri->can_scroll_horizontally();
            });

        bool selection_changed = false;

        if(bar_press)
        {
            scrollbars_changed = start_scrollbar_drag(scrollbar, x, y, redraw_box) || scrollbars_changed;
            cursor             = "default";
        } else if(m_allow_selection)
        {
            if((cursor.empty() || cursor == "auto") && text_part_at(m_over_element, x, y))
            {
                cursor = "text";
            }

            const auto word = word_at(x, y, m_over_element);
            if(word)
            {
                const auto anchor = m_sel_anchor.lock();
                if(has_modifier(modifiers, mouse_modifier_shift) && anchor)
                {
                    m_sel_gesture     = true;
                    selection_changed = update_selection_range(word, anchor, redraw_box);
                } else
                {
                    selection_changed = clear_selection(redraw_box);
                    m_sel_anchor      = word;
                    m_sel_gesture     = true;
                    if(m_container)
                    {
                        m_container->on_selection_start();
                    }
                }
            } else if(!has_modifier(modifiers, mouse_modifier_shift))
            {
                m_sel_gesture     = false;
                selection_changed = clear_selection(redraw_box);
            }
        } else
        {
            m_sel_gesture = false;
        }

        m_container->set_cursor(cursor.c_str());

        if(state_was_changed || scrollbars_changed)
        {
            if(state_was_changed)
            {
                m_container->on_mouse_event(m_over_element, mouse_event_enter);
            }
            return update_styles(redraw_box) || selection_changed || scrollbars_changed;
        }

        return selection_changed;
    }

    bool document::on_lbutton_up(pixel_t x, pixel_t y, pixel_t client_x, pixel_t client_y,
                                 mouse_modifiers /*modifiers*/, const std::function<void(const position&)>& redraw_box)
    {
        if(!m_root || !m_root_render)
        {
            return false;
        }
        bool changed = false;
        if(m_thumb_dragging)
        {
            // The release ends the thumb drag; the bars stay visible until the pointer leaves.
            stop_scrollbar_drag();
            changed = update_scrollbar_state(scrollbar_hit_test(x, y, client_x, client_y), redraw_box);
        }
        if(m_over_element)
        {
            changed = m_over_element->on_lbutton_up(m_active_element == m_over_element) || changed;
        }
        if(m_sel_gesture)
        {
            m_sel_gesture = false;
            if(m_container)
            {
                m_container->on_selection_end();
            }
        }
        changed = flush_redraw(redraw_box) || changed;
        if(changed)
        {
            return redraw_box ? update_styles(redraw_box) : true;
        }
        return false;
    }

    bool document::on_lbutton_double_click(pixel_t x, pixel_t y, pixel_t client_x, pixel_t client_y,
                                           mouse_modifiers /*modifiers*/,
                                           const std::function<void(const position&)>& redraw_box)
    {
        if(!m_root || !m_root_render || !m_allow_selection)
        {
            return false;
        }

        if(scrollbar_hit_test(x, y, client_x, client_y).on_strip)
        {
            // A double click on a scrollbar never selects text.
            return false;
        }

        element::ptr over_el = m_root_render->get_element_by_point(x, y, client_x, client_y, x, y, nullptr);
        const auto   word    = word_at(x, y, over_el);
        if(!word)
        {
            return false;
        }

        // The press already started the gesture; select the whole word under the cursor.
        m_sel_gesture = true;
        m_sel_anchor  = word;
        return update_selection_range(word, word, redraw_box);
    }

    bool document::flush_redraw(const std::function<void(const position&)>& redraw_box)
    {
        if(!m_redraw_requested)
        {
            return false;
        }
        m_redraw_requested = false;
        if(redraw_box)
        {
            position viewport(0_px, 0_px, m_size.width, m_size.height);
            if(m_container)
            {
                m_container->get_viewport(viewport);
            }
            redraw_box(position(0_px, 0_px, std::max(m_size.width, viewport.right()),
                                std::max(m_size.height, viewport.bottom())));
        }
        return true;
    }

    bool document::on_button_cancel(const std::function<void(const position&)>& redraw_box)
    {
        m_active_element = nullptr;
        // A cancelled button press also cancels a thumb drag, so the following leave clears the bars.
        stop_scrollbar_drag();
        if(m_sel_gesture)
        {
            m_sel_gesture = false;
            if(m_container)
            {
                m_container->on_selection_end();
            }
        }
        return on_mouse_leave(redraw_box);
    }

    void document::update_current_scroll_element(const element::ptr& el)
    {
        for(auto cur = el; cur; cur = cur->parent())
        {
            if(const auto ri = cur->get_render_item())
            {
                if(ri->can_scroll_vertically() || ri->can_scroll_horizontally())
                {
                    m_current_scroll_el = cur;
                    return;
                }
            }
        }
        m_current_scroll_el.reset();
    }

    bool document::change_focus(const element::ptr& el, bool focus_visible)
    {
        const auto current = m_focused_element.lock();

        // Text-entry controls always match :focus-visible while focused, even when the focus was moved
        // by the mouse or by a script. This matches Chrome's focus-visible heuristic.
        const bool visible = focus_visible || (el && el->accepts_keyboard_input());

        if(current == el)
        {
            if(!el || m_focus_visible == visible)
            {
                return false;
            }
            m_focus_visible = visible;
            return el->set_pseudo_class(_focus_visible_, visible);
        }

        bool changed = false;

        const auto set_focus_within = [&changed](const element::ptr& focused, bool add) {
            for(auto ancestor = focused; ancestor; ancestor = ancestor->parent())
            {
                if(ancestor->set_pseudo_class(_focus_within_, add))
                {
                    changed = true;
                }
            }
        };

        if(current)
        {
            if(current->set_pseudo_class(_focus_, false))
            {
                changed = true;
            }
            if(current->set_pseudo_class(_focus_visible_, false))
            {
                changed = true;
            }
            set_focus_within(current, false);
        }

        m_focused_element = el;
        m_focus_visible   = el && visible;

        if(el)
        {
            // Focus moving into a scrollable overflow container makes it the keyboard scroll target;
            // focusing an element outside every scrollable container clears the target.
            update_current_scroll_element(el);
            if(el->set_pseudo_class(_focus_, true))
            {
                changed = true;
            }
            if(el->set_pseudo_class(_focus_visible_, visible))
            {
                changed = true;
            }
            set_focus_within(el, true);
        }

        if(m_container)
        {
            m_container->on_focus_change(el, el ? el->get_attr("id") : nullptr,
                                         el ? el->get_control_type() : control_type::none,
                                         el ? el->get_control_data() : control_data{});
        }

        return changed;
    }

    bool document::update_focused(const control_data& data, const std::function<void(const position&)>& redraw_box)
    {
        const auto el = m_focused_element.lock();
        if(!el)
        {
            return false;
        }

        const bool styles_changed = el->update_focused(data);
        if(styles_changed && redraw_box)
        {
            update_styles(redraw_box);
        }
        if(redraw_box)
        {
            redraw_box(element_document_position(el));
            flush_redraw(redraw_box);
        }
        return true;
    }

    bool document::submit_form(const std::shared_ptr<element>& form, const std::shared_ptr<element>& submitter)
    {
        return form && form->submit_form(submitter);
    }

    bool document::submit_focused_form(const std::function<void(const position&)>& redraw_box)
    {
        auto el = m_focused_element.lock();
        if(!el)
        {
            return false;
        }
        while(el && el->tag() != _form_)
        {
            el = el->parent();
        }
        if(!el)
        {
            return false;
        }
        const bool ret = submit_form(el);
        if(ret && redraw_box)
        {
            redraw_box(element_document_position(el));
        }
        return ret;
    }

    bool document::set_focus(const element::ptr& el, bool focus_visible,
                             const std::function<void(const position&)>& redraw_box)
    {
        if(el && !is_focusable(el))
        {
            return false;
        }
        const bool changed = change_focus(el, focus_visible);
        if(changed && redraw_box)
        {
            update_styles(redraw_box);
        }
        if(el && focus_visible)
        {
            const position::vector damaged_boxes = el->ensure_visible(scroll_alignment::nearest);
            if(redraw_box)
            {
                for(const auto& box : damaged_boxes)
                {
                    redraw_box(box);
                }
            }
        }
        return changed;
    }

    bool document::is_focusable(const element::ptr& el) const
    {
        if(!el->can_be_focused())
        {
            return false;
        }
        if(is_one_of(el->css().get_display(), display_none, display_contents))
        {
            return false;
        }
        return el->css().get_visibility() == visibility_visible;
    }

    void document::collect_tabbable(const element::ptr& el, bool inert, std::vector<element::ptr>& result) const
    {
        if(el->css().get_display() == display_none)
        {
            return;
        }

        const bool el_inert = inert || el->get_attr("inert") != nullptr;
        if(!el_inert && is_focusable(el))
        {
            const auto tab_index = el->tab_index();
            if(!tab_index || *tab_index >= 0)
            {
                result.push_back(el);
            }
        }

        for(const auto& child : el->children())
        {
            collect_tabbable(child, el_inert, result);
        }
    }

    std::vector<element::ptr> document::tabbable_elements() const
    {
        std::vector<element::ptr> elements;
        if(m_root)
        {
            collect_tabbable(m_root, false, elements);
            std::stable_sort(elements.begin(), elements.end(), [](const element::ptr& a, const element::ptr& b) {
                const int a_index = focus_order_index(a);
                const int b_index = focus_order_index(b);
                if(a_index == 0 || b_index == 0)
                {
                    // Positive tabindex values come first; zero/absent keep document order.
                    return a_index != 0;
                }
                return a_index < b_index;
            });
        }
        return elements;
    }

    std::optional<position> document::focus_next(const std::function<void(const position&)>& redraw_box)
    {
        return focus_step(true, redraw_box);
    }

    std::optional<position> document::focus_prev(const std::function<void(const position&)>& redraw_box)
    {
        return focus_step(false, redraw_box);
    }

    position document::element_document_position(const element::ptr& el) const
    {
        position pos;
        bool     is_first = true;

        const auto add_box = [&pos, &is_first](const position& box) {
            if(is_first)
            {
                pos      = box;
                is_first = false;
            } else
            {
                const pixel_t right  = std::max(pos.right(), box.right());
                const pixel_t bottom = std::max(pos.bottom(), box.bottom());
                pos.x                = std::min(pos.x, box.x);
                pos.y                = std::min(pos.y, box.y);
                pos.width            = right - pos.x;
                pos.height           = bottom - pos.y;
            }
        };

        for(const auto& weak_ri : el->m_renders)
        {
            if(const auto ri = weak_ri.lock())
            {
                // The focus/caret position is the element box, not the area painted by its outline.
                ri->get_rendering_boxes(add_box, false);
            }
        }

        if(is_first)
        {
            return el->get_placement();
        }
        return pos;
    }

    std::optional<position> document::focus_step(bool forward, const std::function<void(const position&)>& redraw_box)
    {
        if(!m_root_render || !m_render_width)
        {
            return std::nullopt;
        }

        const auto elements = tabbable_elements();
        if(elements.empty())
        {
            return std::nullopt;
        }

        const auto current       = m_focused_element.lock();
        const auto it            = std::find(elements.begin(), elements.end(), current);
        const bool in_list       = it != elements.end();
        const auto current_index = in_list ? static_cast<size_t>(std::distance(elements.begin(), it)) : elements.size();

        size_t index  = forward ? 0 : elements.size() - 1;
        bool   picked = false;

        // A tracked scrollable overflow container scopes Tab navigation to the elements inside it:
        // Tab from outside the container focuses its first focusable element, Tab and Shift+Tab walk
        // the elements inside it, and tabbing past the last (first) one leaves the container through
        // the document-wide order.
        if(const auto scroller = m_current_scroll_el.lock())
        {
            std::vector<size_t> inside;
            for(size_t i = 0; i < elements.size(); ++i)
            {
                if(elements[i] != scroller && elements[i]->is_ancestor(scroller))
                {
                    inside.push_back(i);
                }
            }

            const bool in_scope = current && current != scroller && current->is_ancestor(scroller);
            const auto inside_it =
                in_scope && in_list ? std::find(inside.begin(), inside.end(), current_index) : inside.end();
            if(forward)
            {
                if(inside_it != inside.end())
                {
                    const auto next = inside_it + 1;
                    if(next != inside.end())
                    {
                        index  = *next;
                        picked = true;
                    }
                } else if(!inside.empty())
                {
                    index  = inside.front();
                    picked = true;
                }
            } else if(inside_it != inside.end() && inside_it != inside.begin())
            {
                index  = *(inside_it - 1);
                picked = true;
            }
        }

        if(!picked && in_list)
        {
            if(forward)
            {
                index = (current_index + 1) % elements.size();
            } else
            {
                index = (current_index + elements.size() - 1) % elements.size();
            }
        }

        const auto& el = elements[index];
        set_focus(el, true, redraw_box);
        return element_document_position(el);
    }

    void document::get_fixed_boxes(position::vector& fixed_boxes)
    {
        fixed_boxes = m_fixed_boxes;
    }

    void document::add_fixed_box(const position& pos)
    {
        m_fixed_boxes.push_back(pos);
    }

    bool document::resolve_generated_quotes()
    {
        bool regenerated = false;
        int  quote_depth = 0;
        if(m_root)
        {
            resolve_generated_quotes_in(m_root.get(), quote_depth, regenerated);
        }
        return regenerated;
    }

    void document::resolve_generated_quotes_in(element* el, int& quote_depth, bool& regenerated)
    {
        if(el->css().get_display() == display_none)
        {
            // Content that is not rendered does not generate quote marks and does not change the nesting level.
            return;
        }
        if(el->tag() == __tag_before_ || el->tag() == __tag_after_)
        {
            if(el->resolve_quotes(quote_depth))
            {
                // The regenerated text nodes need their computed styles before the render tree is built.
                el->compute_styles();
                regenerated = true;
            }
        }
        for(const auto& child : el->children())
        {
            resolve_generated_quotes_in(child.get(), quote_depth, regenerated);
        }
    }

    void document::rebuild_render_tree()
    {
        LITEHTML_PERF_COUNT("document: render tree rebuilds");
        // New render items have no computed intrinsic sizes and no layout yet.
        invalidate_layout_cache();
        // Reuse scroll state for surviving boxes; layout will clamp it to their new sizes.
        std::map<element::ptr, std::shared_ptr<scroll_view>> scroll_views;
        const auto save_scroll_views = [&](const auto& self, const std::shared_ptr<render_item>& item) -> void {
            if(item->m_scroll_view)
            {
                scroll_views.emplace(item->src_el(), item->m_scroll_view);
            }
            for(const auto& child : item->children())
            {
                self(self, child);
            }
        };
        if(m_root_render)
        {
            save_scroll_views(save_scroll_views, m_root_render);
        }
        m_root_render.reset();
        if(!m_root)
        {
            return;
        }
        m_root->clear_renders();
        m_root_render = m_root->create_render_item(nullptr);
        fix_tables_layout();
        if(m_root_render)
        {
            m_root_render = m_root_render->init();
            if(!scroll_views.empty())
            {
                const auto restore_scroll_views = [&](const auto&                         self,
                                                      const std::shared_ptr<render_item>& item) -> void {
                    auto saved = scroll_views.find(item->src_el());
                    if(saved != scroll_views.end() && item->uses_overflow_scroll_view())
                    {
                        item->m_scroll_view = saved->second;
                    }
                    for(const auto& child : item->children())
                    {
                        self(self, child);
                    }
                };
                restore_scroll_views(restore_scroll_views, m_root_render);
            }
        }
    }

    bool document::update_styles(const std::function<void(const position&)>& redraw_box)
    {
        styles_update update;
        const bool    changed = m_root->find_styles_changes(redraw_box, update);
        if(changed && resolve_generated_quotes())
        {
            // The quote text of the generated content changed, so the render tree has to be rebuilt.
            update.render_tree_changed = true;
        }
        if(update.render_tree_changed || update.layout_changed)
        {
            // The cached intrinsic sizes and the layout feature flags describe the old styles.
            invalidate_layout_cache();
        }

        const auto redraw_everything = [&]() {
            const auto old_size = m_size;
            render(*m_render_width);
            position viewport;
            container()->get_viewport(viewport);
            redraw_box(position(0_px, 0_px, std::max({old_size.width, m_size.width, viewport.right()}),
                                std::max({old_size.height, m_size.height, viewport.bottom()})));
        };

        if(update.render_tree_changed)
        {
            rebuild_render_tree();
            if(m_render_width)
            {
                redraw_everything();
            }
        } else if(update.layout_changed && !relayout_after_style_change(update, redraw_box) && m_render_width)
        {
            // The change could not be kept inside a subtree: lay out the whole document again.
            redraw_everything();
        } else if(update.stacking_changed || update.bounds_changed)
        {
            if(update.stacking_changed && m_root_render)
            {
                // A paint-only opacity/mask change altered stacking ownership; refresh it in place.
                m_root_render->refresh_stacking_contexts();
            }
            if(update.bounds_changed && m_root_render)
            {
                // Paint-only overflow (e.g. text-shadow) changed without a relayout: refresh paint culling bounds.
                m_root_render->calc_bounds();
            }
        }
        return changed;
    }

    std::shared_ptr<render_item> document::relayout_root_for(const std::shared_ptr<render_item>& item,
                                                             const styles_update&                update) const
    {
        const auto is_changed = [&update](const std::shared_ptr<render_item>& candidate) {
            const auto el = candidate->src_el();
            return std::find(update.changed_elements.begin(), update.changed_elements.end(), el) !=
                   update.changed_elements.end();
        };
        // Out-of-flow boxes are laid out by render_positioned() with a containing block that is not
        // the one stored on the item, so they can only be laid out again by a full render.
        for(auto el = item; el; el = el->parent())
        {
            if(is_one_of(el->src_el()->css().get_position(), element_position_absolute, element_position_fixed))
            {
                return nullptr;
            }
        }
        // The changed element's own border box may change, so its parent is the first candidate.
        for(auto candidate = item ? item->parent() : nullptr; candidate; candidate = candidate->parent())
        {
            if(is_changed(candidate))
            {
                continue;
            }
            if(candidate->is_flex_item() || candidate->is_grid_item())
            {
                // The surrounding flex/grid layout may depend on this item's intrinsic size.
                continue;
            }
            if(is_one_of(candidate->src_el()->css().get_display(), display_table_row_group, display_table_header_group,
                         display_table_footer_group, display_table_row, display_table_cell, display_table_column,
                         display_table_column_group, display_table_caption))
            {
                // Table boxes are laid out by the table algorithm, not on their own.
                continue;
            }
            if(!candidate->has_definite_size())
            {
                continue;
            }
            if(!candidate->src_el()->is_block_formatting_context() && candidate->has_outer_floats())
            {
                // A fresh formatting context would not flow the content around the outer floats.
                continue;
            }
            return candidate;
        }
        return m_root_render;
    }

    bool document::relayout_after_style_change(styles_update&                              update,
                                               const std::function<void(const position&)>& redraw_box)
    {
        if(!m_root_render || !m_render_width)
        {
            return false;
        }

        std::vector<std::shared_ptr<render_item>> roots;
        for(const auto& item : update.changed_renders)
        {
            if(!item)
            {
                continue;
            }
            auto root = relayout_root_for(item, update);
            if(!root)
            {
                return false;
            }
            if(std::find(roots.begin(), roots.end(), root) == roots.end())
            {
                roots.push_back(root);
            }
        }
        if(roots.empty())
        {
            // The changed boxes are not part of the render tree (e.g. display: contents).
            return false;
        }

        // Drop roots that are covered by another root.
        std::vector<std::shared_ptr<render_item>> top_roots;
        for(const auto& root : roots)
        {
            bool covered = false;
            for(auto parent = root->parent(); parent; parent = parent->parent())
            {
                if(std::find(roots.begin(), roots.end(), parent) != roots.end())
                {
                    covered = true;
                    break;
                }
            }
            if(!covered)
            {
                top_roots.push_back(root);
            }
        }
        roots = std::move(top_roots);

        const auto outline_box = [](const std::shared_ptr<render_item>& item) {
            position box  = item->pos();
            box          += item->get_paddings();
            box          += item->get_borders();
            box          += item->get_margins();
            return box;
        };

        if(m_translations_applied)
        {
            m_root_render->reset_translations();
            m_translations_applied = false;
        }
        // A style change may add a transform even when the document had none before; the flags are
        // recomputed by the next full render.
        m_has_transforms  = true;
        m_has_fixed_boxes = true;
        ++m_layout_generation;
        for(const auto& root : roots)
        {
            if(root == m_root_render)
            {
                return false;
            }
            const position before = outline_box(root);
            root->update_intrinsic_size();
            const auto origin = root->render_origin();
            root->render(origin.x, origin.y, root->cb_context(), nullptr);
            if(root->src_el()->css().get_position() == element_position_relative)
            {
                // The parent applied the relative shift after the original layout.
                root->apply_relative_shift(root->cb_context());
            }
            const position after = outline_box(root);
            if(after.x != before.x || after.y != before.y || after.width != before.width ||
               after.height != before.height)
            {
                // The change was not contained after all; the caller lays out the document again.
                return false;
            }
        }

        const size old_size = m_size;

        // Positioned descendants and fixed boxes may depend on the new layout of the subtrees.
        m_fixed_boxes.clear();
        m_root_render->render_positioned(render_all);
        m_size = {};
        m_root_render->finalize_layout(m_size, render_all);
        m_translations_applied = m_has_transforms;

        // Report the new areas; the old ones were reported before the styles were recomputed.
        for(const auto& root : roots)
        {
            root->get_rendering_boxes(redraw_box);
        }
        for(const auto& item : update.changed_renders)
        {
            if(item)
            {
                item->get_rendering_boxes(redraw_box);
            }
        }
        if(old_size.width != m_size.width || old_size.height != m_size.height)
        {
            redraw_box(position(0_px, 0_px, old_size.width, old_size.height));
            redraw_box(position(0_px, 0_px, m_size.width, m_size.height));
        }
        return true;
    }

    bool document::media_changed()
    {
        container()->get_media_features(m_media);
        if(update_media_lists(m_media))
        {
            rebuild_selection_style();
            m_root->refresh_styles();
            m_root->compute_styles();
            resolve_generated_quotes();
            rebuild_render_tree();
            return true;
        }
        return false;
    }

    bool document::lang_changed()
    {
        if(m_root)
        {
            std::string culture;
            container()->get_language(m_lang, culture);
            if(!culture.empty())
            {
                m_culture = m_lang + '-' + culture;
            } else
            {
                m_culture.clear();
            }
            m_root->refresh_styles();
            m_root->compute_styles();
            resolve_generated_quotes();
            rebuild_render_tree();
            return true;
        }
        return false;
    }

    // Apply media features (determine which selectors are active).
    bool document::update_media_lists(const media_features& features)
    {
        bool update_styles = false;
        for(auto& media_list : m_media_lists)
        {
            if(media_list->apply_media_features(features))
            {
                update_styles = true;
            }
        }
        return update_styles;
    }

    void document::add_media_list(const media_query_list_list::ptr& list)
    {
        if(list && !contains(m_media_lists, list))
        {
            m_media_lists.push_back(list);
        }
    }

    namespace
    {
        // https://www.w3.org/TR/CSS21/tables.html#anonymous-boxes
        bool is_table_box(style_display display)
        {
            return is_one_of(display, display_table, display_inline_table);
        }

        bool is_row_group_box(style_display display)
        {
            return is_one_of(display, display_table_row_group, display_table_header_group, display_table_footer_group);
        }

        // A "proper table child" per CSS 2.1 17.2.1.
        bool is_proper_table_child(style_display display)
        {
            return is_one_of(display, display_table_row, display_table_row_group, display_table_header_group,
                             display_table_footer_group, display_table_column, display_table_column_group,
                             display_table_caption);
        }

        // A box that does not interrupt a sequence of consecutive siblings. Only collapsible white
        // space may be skipped: with `white-space: pre` the spaces are content and belong to the
        // anonymous cell generated around them.
        bool is_skippable_table_sibling(const render_item& el)
        {
            const element& src = *el.src_el();
            return src.is_white_space() || src.is_comment() || src.css().get_display() == display_none;
        }

        // CSS 2.1 17.2.1 step 3.2: a proper table child is misparented when its parent cannot hold
        // it, in which case an anonymous table is generated around it.
        bool is_misparented_table_child(style_display display, const std::shared_ptr<render_item>& parent)
        {
            const style_display parent_display = parent->src_el()->css().get_display();
            switch(display)
            {
            case display_table_row:
                return !is_row_group_box(parent_display) && !is_table_box(parent_display);
            case display_table_column:
                return parent_display != display_table_column_group && !is_table_box(parent_display);
            default:
                return !is_table_box(parent_display);
            }
        }

        // An internal table box or a caption: the boxes white space between which is not rendered
        // (CSS 2.1 17.2.1 stage 1).
        bool is_internal_table_box(style_display display)
        {
            return is_proper_table_child(display) || display == display_table_cell;
        }

        // The parent can hold table rows, row groups, columns, column groups and captions, so a
        // white space only inline box inside it is not part of the content.
        bool is_tabular_container(style_display display)
        {
            return is_table_box(display) || is_row_group_box(display) || display == display_table_row;
        }

        bool is_any_table_box(style_display display)
        {
            return is_tabular_container(display) || is_internal_table_box(display);
        }

        // Collects only tabular boxes in post-order (children before parent, siblings in forward order
        // when iterated in reverse), skipping non-tabular leaf nodes (e.g. text runs) and avoiding
        // shared_ptr refcount churn on the traversal stack.
        template <class Fn>
        bool walk_table_boxes(const std::shared_ptr<render_item>&               root,
                              std::vector<const std::shared_ptr<render_item>*>& stack,
                              std::vector<std::shared_ptr<render_item>>& order, bool& any_table_box, Fn&& process)
        {
            stack.clear();
            order.clear();
            any_table_box = false;
            if(!root)
            {
                return false;
            }
            if(!root->children().empty() || is_any_table_box(root->src_el()->css().get_display()))
            {
                stack.push_back(&root);
            }
            while(!stack.empty())
            {
                const std::shared_ptr<render_item>* cur_ptr = stack.back();
                stack.pop_back();
                const render_item* cur = cur_ptr->get();
                if(is_any_table_box(cur->src_el()->css().get_display()))
                {
                    order.push_back(*cur_ptr);
                    any_table_box = true;
                }
                for(const auto& child : cur->children())
                {
                    if(!child->children().empty() || is_any_table_box(child->src_el()->css().get_display()))
                    {
                        stack.push_back(&child);
                    }
                }
            }

            bool changed = false;
            for(auto it = order.rbegin(); it != order.rend(); ++it)
            {
                if(process(*it))
                {
                    changed = true;
                }
            }
            return changed;
        }
    } // namespace

    void document::fix_tables_layout()
    {
        if(!m_root_render)
        {
            return;
        }
        std::vector<const std::shared_ptr<render_item>*> stack;
        std::vector<std::shared_ptr<render_item>>        order;
        // The stages of CSS 2.1 17.2.1 run in order and are repeated until the tree stops changing:
        // a box generated by one stage can make another one necessary (a row around cells still
        // needs a table, a table row needs its cell wrappers). The stages must not short-circuit
        // each other, so every one of them always runs when any tabular box exists.
        for(int round = 0; round < 100; round++)
        {
            bool any_table = false;
            bool changed   = walk_table_boxes(
                m_root_render, stack, order, any_table,
                [this](const std::shared_ptr<render_item>& box) { return drop_irrelevant_table_boxes(box); });
            if(!any_table)
            {
                break;
            }
            changed |= walk_table_boxes(
                m_root_render, stack, order, any_table,
                [this](const std::shared_ptr<render_item>& box) { return fix_table_child_wrappers(box); });
            changed |=
                walk_table_boxes(m_root_render, stack, order, any_table,
                                 [this](const std::shared_ptr<render_item>& box) { return fix_table_cell_rows(box); });
            changed |=
                walk_table_boxes(m_root_render, stack, order, any_table,
                                 [this](const std::shared_ptr<render_item>& box) { return fix_table_parents(box); });
            if(!changed)
            {
                break;
            }
        }
    }

    bool document::walk_render_tree(const std::shared_ptr<render_item>&                             box,
                                    const std::function<bool(const std::shared_ptr<render_item>&)>& process)
    {
        if(!box)
        {
            return false;
        }

        // Collect the nodes once before mutating the tree. Processing in reverse collection order visits
        // every original node after its descendants without snapshotting each node's children.
        std::vector<std::shared_ptr<render_item>> stack;
        std::vector<std::shared_ptr<render_item>> order;
        stack.push_back(box);
        while(!stack.empty())
        {
            auto current = std::move(stack.back());
            stack.pop_back();
            order.push_back(current);
            for(const auto& child : current->children())
            {
                stack.push_back(child);
            }
        }

        bool changed = false;
        for(auto it = order.rbegin(); it != order.rend(); ++it)
        {
            if(process(*it))
            {
                changed = true;
            }
        }
        return changed;
    }

    // Stage 1 of CSS 2.1 17.2.1: a white space only inline box that sits between two table boxes
    // (or next to the boundary of the tabular container) is not rendered. This holds whatever the
    // white-space property says: the spaces inside a `white-space: pre` table are only the
    // indentation of the markup, while spaces next to real content stay and become a cell.
    bool document::drop_irrelevant_table_boxes(const std::shared_ptr<render_item>& box)
    {
        if(!is_tabular_container(box->src_el()->css().get_display()))
        {
            return false;
        }

        auto& children = box->children();

        // The rendered children; a run of white space only boxes is looked at as a whole.
        struct rendered_child
        {
            std::shared_ptr<render_item> el;
            style_display                display;
            bool                         is_space;
        };
        std::vector<rendered_child> items;
        items.reserve(children.size());
        for(const auto& el : children)
        {
            const element& src = *el->src_el();
            if(src.is_comment() || src.css().get_display() == display_none)
            {
                continue;
            }
            items.push_back({el, src.css().get_display(), src.is_space()});
        }

        std::vector<bool> remove(items.size(), false);
        bool              any_removed = false;
        for(size_t i = 0; i < items.size();)
        {
            if(!items[i].is_space)
            {
                i++;
                continue;
            }
            const size_t first = i;
            while(i < items.size() && items[i].is_space)
            {
                i++;
            }
            const bool previous_is_table_box = first == 0 || is_internal_table_box(items[first - 1].display);
            const bool next_is_table_box     = i == items.size() || is_internal_table_box(items[i].display);
            if(previous_is_table_box && next_is_table_box)
            {
                for(size_t cur = first; cur < i; cur++)
                {
                    remove[cur] = true;
                }
                any_removed = true;
            }
        }
        if(!any_removed)
        {
            return false;
        }

        size_t item_index = 0;
        size_t out_index  = 0;
        for(size_t child_index = 0; child_index < children.size(); ++child_index)
        {
            const element& src = *children[child_index]->src_el();
            if(src.is_comment() || src.css().get_display() == display_none)
            {
                if(out_index != child_index)
                {
                    children[out_index] = std::move(children[child_index]);
                }
                ++out_index;
                continue;
            }
            if(!remove[item_index])
            {
                if(out_index != child_index)
                {
                    children[out_index] = std::move(children[child_index]);
                }
                ++out_index;
            }
            ++item_index;
        }
        children.resize(out_index);
        return true;
    }

    // Stage 2 of CSS 2.1 17.2.1: generate the missing child wrappers of a table, row group or row.
    bool document::fix_table_child_wrappers(const std::shared_ptr<render_item>& box)
    {
        switch(box->src_el()->css().get_display())
        {
        case display_table:
        case display_inline_table:
            // A table's improper children are wrapped in an anonymous table-row.
            return wrap_improper_children(box, is_proper_table_child, display_table_row);
        case display_table_row_group:
        case display_table_header_group:
        case display_table_footer_group:
            return wrap_improper_children(
                box, [](style_display child_display) { return child_display == display_table_row; }, display_table_row);
        case display_table_row:
            return wrap_improper_children(
                box, [](style_display child_display) { return child_display == display_table_cell; },
                display_table_cell);
        default:
            return false;
        }
    }

    // Stage 3 of CSS 2.1 17.2.1: a cell outside a row gets an anonymous table-row.
    bool document::fix_table_cell_rows(const std::shared_ptr<render_item>& box)
    {
        if(box->src_el()->css().get_display() != display_table_cell)
        {
            return false;
        }
        const auto parent = box->parent();
        if(!parent || parent->src_el()->css().get_display() == display_table_row)
        {
            return false;
        }
        return wrap_siblings(
            box, [](style_display sibling_display) { return sibling_display == display_table_cell; },
            display_table_row);
    }

    // Stage 3 of CSS 2.1 17.2.1: a proper table child that cannot stay in its parent gets an
    // anonymous table around it and its consecutive proper table child siblings.
    bool document::fix_table_parents(const std::shared_ptr<render_item>& box)
    {
        const style_display display = box->src_el()->css().get_display();
        if(!is_proper_table_child(display))
        {
            return false;
        }
        const auto parent = box->parent();
        if(!parent || !is_misparented_table_child(display, parent))
        {
            return false;
        }
        // The anonymous table is inline-level when it is generated inside an inline box.
        const style_display table_display =
            parent->src_el()->css().get_display() == display_inline ? display_inline_table : display_table;
        return wrap_siblings(box, is_proper_table_child, table_display);
    }

    std::shared_ptr<render_item> document::create_anonymous_table_box(const std::shared_ptr<render_item>& parent,
                                                                      style_display                       display)
    {
        element::ptr anon_tag = std::make_shared<html_tag>(
            parent->src_el(), std::string("display:") + std::string(style_display_strings[display]));

        std::shared_ptr<render_item> anon_ri;
        if(is_table_box(display))
        {
            anon_ri = std::make_shared<render_item_table>(anon_tag);
        } else if(display == display_table_row)
        {
            anon_ri = std::make_shared<render_item_table_row>(anon_tag);
        } else if(display == display_table_cell)
        {
            anon_tag->set_tagName("table_cell");
            anon_ri = std::make_shared<render_item_block>(anon_tag);
        } else
        {
            anon_ri = std::make_shared<render_item_table_part>(anon_tag);
        }
        anon_ri->parent(parent);
        return anon_ri;
    }

    bool document::wrap_children_in_anonymous_box(const std::shared_ptr<render_item>&              parent,
                                                  style_display                                    wrapper_display,
                                                  const std::vector<std::shared_ptr<render_item>>& items)
    {
        if(items.empty())
        {
            return false;
        }

        auto& children  = parent->children();
        auto  insert_at = std::find(children.begin(), children.end(), items.front());
        if(insert_at == children.end())
        {
            return false;
        }

        auto anon_ri = create_anonymous_table_box(parent, wrapper_display);
        anon_ri->children().reserve(items.size());
        for(const auto& el : items)
        {
            anon_ri->add_child(el);
        }

        const auto is_first_item = [&](const std::shared_ptr<render_item>& child) { return child == items.front(); };
        bool       inserted      = false;
        std::vector<std::shared_ptr<render_item>> updated;
        updated.reserve(children.size() - items.size() + 1);
        for(auto& child : children)
        {
            if(!inserted && is_first_item(child))
            {
                updated.push_back(anon_ri);
                inserted = true;
            }
            if(std::find(items.begin(), items.end(), child) != items.end())
            {
                continue;
            }
            updated.push_back(std::move(child));
        }
        children = std::move(updated);
        return true;
    }

    bool document::wrap_improper_children(const std::shared_ptr<render_item>&       box,
                                          const std::function<bool(style_display)>& is_content,
                                          style_display                             wrapper_display)
    {
        std::vector<std::vector<std::shared_ptr<render_item>>> runs;
        std::vector<std::shared_ptr<render_item>>              run;

        for(const auto& el : box->children())
        {
            if(is_content(el->src_el()->css().get_display()))
            {
                if(!run.empty())
                {
                    runs.push_back(run);
                    run.clear();
                }
                continue;
            }
            if(run.empty() && is_skippable_table_sibling(*el))
            {
                continue;
            }
            run.push_back(el);
        }
        if(!run.empty())
        {
            runs.push_back(run);
        }

        bool changed = false;
        for(auto& items : runs)
        {
            // Skippable boxes at the end of a run stay where they are.
            while(!items.empty() && is_skippable_table_sibling(*items.back()))
            {
                items.pop_back();
            }
            changed = wrap_children_in_anonymous_box(box, wrapper_display, items) || changed;
        }
        return changed;
    }

    bool document::wrap_siblings(const std::shared_ptr<render_item>&       el,
                                 const std::function<bool(style_display)>& in_run, style_display wrapper_display)
    {
        const auto parent = el->parent();
        if(!parent)
        {
            return false;
        }

        auto& children = parent->children();
        auto  cur      = std::find(children.begin(), children.end(), el);
        if(cur == children.end())
        {
            return false;
        }

        auto first = cur;
        for(auto prev = cur; prev != children.begin();)
        {
            --prev;
            if(in_run((*prev)->src_el()->css().get_display()))
            {
                first = prev;
            } else if(!is_skippable_table_sibling(**prev))
            {
                break;
            }
        }

        auto last = cur;
        for(auto next = std::next(cur); next != children.end(); ++next)
        {
            if(in_run((*next)->src_el()->css().get_display()))
            {
                last = next;
            } else if(!is_skippable_table_sibling(**next))
            {
                break;
            }
        }

        std::vector<std::shared_ptr<render_item>> items;
        for(auto it = first;; ++it)
        {
            items.push_back(*it);
            if(it == last)
            {
                break;
            }
        }
        return wrap_children_in_anonymous_box(parent, wrapper_display, items);
    }

    void document::append_children_from_string(element& parent, const char* str, bool replace_existing)
    {
        // parent must belong to this document
        if(parent.get_document().get() != this)
        {
            return;
        }

        GumboOptions opts = kGumboDefaultOptions;
        // This is require to prevent creating html, head, body tags around the fragment
        // Although Gumbo always creates html tag anyway. We have to ignore it in create_node.
        opts.fragment_context = GUMBO_TAG_BODY;
        // parse document into GumboOutput
        GumboOutput* output = gumbo_parse_with_options(&opts, str, strlen(str));

        // Create litehtml::elements.
        elements_list child_elements;
        // Create elements excluding the root node
        const std::string source(str);
        create_node(output->root, child_elements, true, false, &source);

        // Destroy GumboOutput
        gumbo_destroy_output(&kGumboDefaultOptions, output);

        if(replace_existing)
        {
            parent.clearRecursive();
        }

        // Let's process created elements tree
        for(const auto& child : child_elements)
        {
            // Add the child element to parent
            parent.appendChild(child);

            // apply master CSS
            if(m_master_css)
            {
                child->apply_stylesheet(*m_master_css);
            }
            if(m_mode == quirks_mode)
            {
                child->apply_stylesheet(pre_parsed_quirks_css());
            }

            // parse elements attributes
            child->parse_attributes();

            // Apply parsed styles.
            child->apply_stylesheet(m_styles);

            // Apply user styles if any
            if(m_user_css)
            {
                child->apply_stylesheet(*m_user_css);
            }

            // Initialize m_css
            child->compute_styles();
        }
        resolve_generated_quotes();
        rebuild_render_tree();
    }

    void document::dump(dumper& cout)
    {
        if(m_root_render)
        {
            m_root_render->dump(cout);
        }
    }

} // namespace litehtml
