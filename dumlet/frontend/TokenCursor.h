#pragma once

#include "Token.h"

namespace dumlet
{
    // A copy of a cursor is an independent, read-only lookahead into the same tokens.
    class TokenCursor
    {
        const std::vector<Token>* tokens_;
        std::size_t position_ = 0;

    public:
        explicit TokenCursor(const std::vector<Token>& tokens) : tokens_(&tokens) {}

        const Token& Peek(std::size_t offset = 0) const
        {
            if (tokens_->empty()) {
                static const Token empty{};
                return empty;
            }
            if (offset >= tokens_->size() - position_)
                return tokens_->back();
            return (*tokens_)[position_ + offset];
        }

        const Token& Previous() const
        {
            return position_ ? (*tokens_)[position_ - 1] : Peek();
        }

        const Token& Advance()
        {
            const Token& token = Peek();
            if (token.kind != TokenKind::End && position_ + 1 < tokens_->size())
                ++position_;
            return token;
        }

        std::size_t Position() const { return position_; }

        void Reset(std::size_t position)
        {
            position_ = tokens_->empty() ? 0 :
                (position < tokens_->size() ? position : tokens_->size() - 1);
        }
    };
}
