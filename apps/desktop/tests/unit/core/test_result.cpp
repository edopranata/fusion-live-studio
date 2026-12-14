#include "core/result.h"

#include <gtest/gtest.h>

#include <memory>

using namespace fusion::core;

TEST(Result, HoldsValue)
{
    Result<int> result = 42;
    ASSERT_TRUE(result);
    EXPECT_EQ(result.value(), 42);
}

TEST(Result, HoldsError)
{
    Result<int> result = makeError(ErrorCode::NotFound, "test", "missing");
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::NotFound);
    EXPECT_EQ(result.error().module, QStringLiteral("test"));
}

TEST(Result, SupportsMoveOnlyValues)
{
    Result<std::unique_ptr<int>> result = std::make_unique<int>(7);
    ASSERT_TRUE(result);
    std::unique_ptr<int> value = std::move(result).value();
    EXPECT_EQ(*value, 7);
}

TEST(Result, VoidSuccessAndError)
{
    Result<void> ok;
    EXPECT_TRUE(ok);

    Result<void> failed = makeError(ErrorCode::IoError, "test", "disk full");
    ASSERT_FALSE(failed);
    EXPECT_EQ(failed.error().code, ErrorCode::IoError);
}

TEST(Error, StringContainsAllFields)
{
    const Error error = makeError(ErrorCode::DatabaseError, "storage", "locked", "retry later",
                                  ErrorSeverity::Warning);
    const QString text = error.toString();
    EXPECT_TRUE(text.contains(QStringLiteral("warning")));
    EXPECT_TRUE(text.contains(QStringLiteral("storage")));
    EXPECT_TRUE(text.contains(QStringLiteral("DatabaseError")));
    EXPECT_TRUE(text.contains(QStringLiteral("locked")));
    EXPECT_TRUE(text.contains(QStringLiteral("retry later")));
}

TEST(Error, UserMessageIncludesRecoverySuggestion)
{
    const Error error = makeError(ErrorCode::NotFound, "x", "File missing.", "Choose another.");
    EXPECT_EQ(error.userMessage(), QStringLiteral("File missing.\n\nChoose another."));
    EXPECT_EQ(makeError(ErrorCode::NotFound, "x", "Only").userMessage(), QStringLiteral("Only"));
}
