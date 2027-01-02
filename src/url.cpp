// Copyright (C) 2020-2021 Primate Labs Inc.
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are
// met:
//
//    * Redistributions of source code must retain the above copyright
// notice, this list of conditions and the following disclaimer.
//    * Redistributions in binary form must reproduce the above
// copyright notice, this list of conditions and the following disclaimer
// in the documentation and/or other materials provided with the
// distribution.
//    * Neither the names of the copyright holders nor the names of their
// contributors may be used to endorse or promote products derived from
// this software without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
// "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
// LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
// A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
// OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
// SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
// LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
// DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
// THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
// (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

#include "url.h"

#include <sstream>
#include <algorithm>
#include <cctype>
#include <iterator>
#include "codepoint.h"
#include "url_path.h"
#include <iomanip>

namespace litehtml
{
    namespace
    {
        std::string url_lower_ascii(std::string text)
        {
            std::transform(text.begin(), text.end(), text.begin(),
                           [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
            return text;
        }

        bool url_ascii_whitespace(char ch)
        {
            return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\f';
        }

        int url_hex_digit(char ch)
        {
            if(ch >= '0' && ch <= '9')
            {
                return ch - '0';
            }
            if(ch >= 'a' && ch <= 'f')
            {
                return ch - 'a' + 10;
            }
            if(ch >= 'A' && ch <= 'F')
            {
                return ch - 'A' + 10;
            }
            return -1;
        }
    } // namespace

    std::optional<std::string> data_url(const std::string& src)
    {
        const auto c0_or_space = [](char ch) { return static_cast<unsigned char>(ch) <= 0x20; };
        auto       begin       = std::find_if_not(src.begin(), src.end(), c0_or_space);
        auto       end =
            std::find_if_not(src.rbegin(), std::string::const_reverse_iterator(begin), c0_or_space).base();
        std::string url;
        url.reserve(static_cast<size_t>(end - begin));
        std::copy_if(begin, end, std::back_inserter(url),
                     [](char ch) { return ch != '\t' && ch != '\n' && ch != '\r'; });
        if(url_lower_ascii(url.substr(0, 5)) != "data:")
        {
            return std::nullopt;
        }
        return url;
    }

    std::optional<std::string> data_url_bytes(std::string_view url)
    {
        // The fragment is not part of the body; percent-encoded '#' still is.
        url              = url.substr(0, url.find('#'));
        const auto comma = url.find(',');
        if(comma == std::string_view::npos)
        {
            return std::nullopt;
        }
        auto metadata = url.substr(5, comma - 5);
        while(!metadata.empty() && url_ascii_whitespace(metadata.back()))
        {
            metadata.remove_suffix(1);
        }
        bool base64 = false;
        if(metadata.size() >= 6 &&
           url_lower_ascii(std::string(metadata.substr(metadata.size() - 6))) == "base64")
        {
            metadata.remove_suffix(6);
            while(!metadata.empty() && metadata.back() == ' ')
            {
                metadata.remove_suffix(1);
            }
            base64 = !metadata.empty() && metadata.back() == ';';
        }

        const auto  encoded = url.substr(comma + 1);
        std::string bytes;
        bytes.reserve(encoded.size());
        for(size_t i = 0; i < encoded.size(); ++i)
        {
            if(encoded[i] == '%' && i + 2 < encoded.size())
            {
                const int high = url_hex_digit(encoded[i + 1]);
                const int low  = url_hex_digit(encoded[i + 2]);
                if(high >= 0 && low >= 0)
                {
                    bytes += static_cast<char>((high << 4) | low);
                    i     += 2;
                    continue;
                }
            }
            bytes += encoded[i];
        }
        if(!base64)
        {
            return bytes;
        }

        // WHATWG forgiving Base64: whitespace and omitted padding are allowed.
        bytes.erase(std::remove_if(bytes.begin(), bytes.end(), url_ascii_whitespace), bytes.end());
        if(bytes.size() % 4 == 0)
        {
            for(int i = 0; i < 2 && !bytes.empty() && bytes.back() == '='; ++i)
            {
                bytes.pop_back();
            }
        }
        if(bytes.size() % 4 == 1)
        {
            return std::nullopt;
        }
        constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string                decoded;
        decoded.reserve(bytes.size() / 4 * 3);
        unsigned int buffer = 0;
        int          bits   = 0;
        for(char ch : bytes)
        {
            const auto value = alphabet.find(ch);
            if(value == std::string_view::npos)
            {
                return std::nullopt;
            }
            buffer  = (buffer << 6) | static_cast<unsigned int>(value);
            bits   += 6;
            if(bits >= 8)
            {
                bits    -= 8;
                decoded += static_cast<char>((buffer >> bits) & 0xff);
            }
        }
        return decoded;
    }

    url::url(const std::string& str) :
        str_(str)
    {
        // TODO: Rewrite using tstring_view to avoid unnecessary allocations.
        std::string tmp = str_;

        // Does the URL include a scheme?
        size_t offset = tmp.find(':');
        if(offset != std::string::npos)
        {
            bool valid_scheme = true;
            for(size_t i = 0; i < offset; i++)
            {
                if(!is_url_scheme_codepoint(tmp[i]))
                {
                    valid_scheme = false;
                    break;
                }
            }
            if(valid_scheme)
            {
                scheme_ = tmp.substr(0, offset);
                tmp     = tmp.substr(offset + 1);
            }
        }

        // Does the URL include an authority?  An authority component is preceded
        // by a double slash ("//") and is terminated by the next slash ("/"),
        // question mark ("?"), number sign ("#"), or the end of the URL.

        if(tmp.size() >= 2 && tmp[0] == '/' && tmp[1] == '/')
        {
            tmp        = tmp.substr(2);
            offset     = tmp.size();
            offset     = std::min(offset, tmp.find('/'));
            offset     = std::min(offset, tmp.find('?'));
            offset     = std::min(offset, tmp.find('#'));
            authority_ = tmp.substr(0, offset);
            tmp        = tmp.substr(offset);

            // TODO: Parse the network location into host and port?
        }

        // Does the URL include a fragment?
        offset = tmp.find('#');
        if(offset != std::string::npos)
        {
            fragment_ = tmp.substr(offset + 1);
            tmp       = tmp.substr(0, offset);
        }

        // Does the URL include a query?
        offset = tmp.find('?');
        if(offset != std::string::npos)
        {
            query_ = tmp.substr(offset + 1);
            tmp    = tmp.substr(0, offset);
        }

        // Whatever remains of the URL after removing the scheme, the network
        // location, the query, and the fragment is the path.
        path_ = tmp;
    }

    url::url(const std::string& scheme, const std::string& authority, const std::string& path, const std::string& query,
             const std::string& fragment) :
        scheme_(scheme),
        authority_(authority),
        path_(path),
        query_(query),
        fragment_(fragment)
    {
        std::stringstream tss;

        if(!scheme_.empty())
        {
            tss << scheme_ << ":";
        }
        if(!authority_.empty())
        {
            tss << "//" << authority_;
        }
        if(!path_.empty())
        {
            tss << path_;
        }
        if(!query_.empty())
        {
            tss << "?" << query_;
        }
        if(!fragment_.empty())
        {
            tss << "#" << fragment_;
        }
        str_ = tss.str();
    }

    std::string url::encode(const std::string& str)
    {
        std::ostringstream encoded;
        encoded << std::hex << std::uppercase;

        for(unsigned char c : str)
        {
            if(isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')
            {
                encoded << c;
            } else
            {
                encoded << '%' << std::setw(2) << static_cast<int>(c);
            }
        }

        return encoded.str();
    }

    std::string url::decode(const std::string& str)
    {
        std::string decoded;
        size_t      i = 0;

        while(i < str.size())
        {
            char c = str[i];
            if(c == '%')
            {
                if(i + 2 >= str.size())
                {
                    break;
                }

                // Decode the percent-encoded character
                char hex[3]  = {str[i + 1], str[i + 2], '\0'};
                c            = static_cast<char>(std::strtol(hex, nullptr, 16));
                i           += 2; // Skip the next two characters
            } else if(c == '+')
            {
                // Replace '+' with space
                c = ' ';
            }
            decoded += c;
            i++;
        }

        return decoded;
    }

    url resolve(const url& b, const url& r)
    {
        // The resolution algorithm roughly follows the resolution algorithm
        // outlined in Section 5.2 (in particular Section 5.2.2) of RFC 3986.  The
        // major difference between the resolution algorithm and resolve() is that
        // resolve() does not attempt to normalize the path components.

        if(r.has_scheme())
        {
            return r;
        }
        if(r.has_authority())
        {
            return {b.scheme(), r.authority(), r.path(), r.query(), r.fragment()};
        }
        if(r.has_path())
        {

            // The relative URL path is either an absolute path or a relative
            // path. If it is an absolute path, build the URL using only the
            // relative path.  If it is a relative path, resolve the relative path
            // against the base path and build the URL using the resolved path.

            if(is_url_path_absolute(r.path()))
            {
                return {b.scheme(), b.authority(), r.path(), r.query(), r.fragment()};
            }
            // RFC 3986 section 5.2.3: a base with an authority and an empty path merges as "/".
            std::string path =
                b.has_authority() && !b.has_path() ? "/" + r.path() : url_path_resolve(b.path(), r.path());
            return {b.scheme(), b.authority(), path, r.query(), r.fragment()};
        }
        if(r.has_query())
        {
            return {b.scheme(), b.authority(), b.path(), r.query(), r.fragment()};
        }
        // The resolved URL never includes the base URL fragment (i.e., it
        // always includes the reference URL fragment).
        return {b.scheme(), b.authority(), b.path(), b.query(), r.fragment()};
    }

} // namespace litehtml
