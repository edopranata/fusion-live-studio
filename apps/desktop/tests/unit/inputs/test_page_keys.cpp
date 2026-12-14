#include "inputs/input_source.h"
#include "inputs/page_keys.h"

#include <QKeyEvent>
#include <QUuid>

#include <gtest/gtest.h>

#include <vector>

using namespace fusion;

namespace {

struct Received {
    QEvent::Type type;
    int key;
    QString text;
};

class KeySource : public inputs::InputSource {
public:
    KeySource() : InputSource(QUuid::createUuid()) {}
    void start() override {}
    void stop() override {}
    void interact(QEvent& event) override
    {
        const bool isKey = event.type() == QEvent::KeyPress || event.type() == QEvent::KeyRelease;
        const auto* key = isKey ? static_cast<QKeyEvent*>(&event) : nullptr;
        received.push_back({event.type(), key ? key->key() : 0, key ? key->text() : QString()});
    }
    std::vector<Received> received;
};

} // namespace

TEST(PageKeysTest, KnownNamesGiveTheirKey)
{
    EXPECT_EQ(inputs::pageKey(QStringLiteral("right"))->key, Qt::Key_Right);
    EXPECT_EQ(inputs::pageKey(QStringLiteral("pagedown"))->key, Qt::Key_PageDown);
    EXPECT_EQ(inputs::pageKey(QStringLiteral("space"))->text, QStringLiteral(" "));
    EXPECT_EQ(inputs::pageKey(QStringLiteral("b"))->text, QStringLiteral("b"));
    EXPECT_TRUE(inputs::pageKey(QStringLiteral("left"))->text.isEmpty());
    EXPECT_FALSE(inputs::pageKey(QStringLiteral("f12")));
    EXPECT_FALSE(inputs::pageKey(QString()));
}

// The page takes focus first, then the key goes down and up.
TEST(PageKeysTest, PressFocusesThePageAndSendsPressAndRelease)
{
    KeySource source;
    ASSERT_TRUE(inputs::pressPageKey(source, QStringLiteral("pagedown")));
    ASSERT_EQ(source.received.size(), 3U);
    EXPECT_EQ(source.received[0].type, QEvent::FocusIn);
    EXPECT_EQ(source.received[1].type, QEvent::KeyPress);
    EXPECT_EQ(source.received[1].key, Qt::Key_PageDown);
    EXPECT_EQ(source.received[2].type, QEvent::KeyRelease);
    EXPECT_EQ(source.received[2].key, Qt::Key_PageDown);

    EXPECT_FALSE(inputs::pressPageKey(source, QStringLiteral("nothing")));
    EXPECT_EQ(source.received.size(), 3U);
}
