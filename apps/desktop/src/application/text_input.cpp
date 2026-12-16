#include "application/text_input.h"

#include <QRegularExpression>

#include <algorithm>

namespace fusion::application {

namespace t = text_settings;
using core::ErrorCode;
using core::makeError;

namespace {

constexpr auto kModule = "application.text";

QString key(const char* name)
{
    return QLatin1String(name);
}

struct Choice {
    const char* key;
    QStringList values;
};

const QList<Choice>& choices()
{
    static const QList<Choice> kChoices = {
        {t::kDirection, {QStringLiteral("left"), QStringLiteral("right")}},
        {t::kCountTo, {QStringLiteral("duration"), QStringLiteral("clock")}},
        {t::kDateLanguage, {QStringLiteral("system"), QStringLiteral("id"), QStringLiteral("en")}},
        {t::kAlign, {QStringLiteral("left"), QStringLiteral("center"), QStringLiteral("right")}},
        {t::kPosition,
         {QStringLiteral("top-left"), QStringLiteral("top-center"), QStringLiteral("top-right"),
          QStringLiteral("middle-left"), QStringLiteral("middle-center"), QStringLiteral("middle-right"),
          QStringLiteral("bottom-left"), QStringLiteral("bottom-center"), QStringLiteral("bottom-right"),
          QStringLiteral("custom")}},
        {t::kBackground,
         {QStringLiteral("none"), QStringLiteral("color"), QStringLiteral("image"), QStringLiteral("video")}},
        {t::kAnimation, {QStringLiteral("none"), QStringLiteral("fade"), QStringLiteral("slide")}},
        {t::kColumn, {QStringLiteral("left"), QStringLiteral("center"), QStringLiteral("right")}},
    };
    return kChoices;
}

struct Range {
    const char* key;
    int low;
    int high;
};

constexpr Range kRanges[] = {
    {t::kSpeed, 20, 1500}, {t::kDuration, 1, kMaxCountdownSeconds}, {t::kSize, 12, 600},
    {t::kMargin, 0, 500},  {t::kOpacity, 0, 100}, {t::kPosX, 0, 10000},
    {t::kPosY, 0, 10000}, {t::kWidth, 20, 100},
};

const QRegularExpression& colorPattern()
{
    static const QRegularExpression kPattern(QStringLiteral("^#[0-9a-fA-F]{6}$"));
    return kPattern;
}

namespace b = credits_blocks;

// One run's text: no control characters (line breaks are blocks), within what is left.
QString runText(const QString& text, int& left)
{
    QString clean;
    clean.reserve(std::min<qsizetype>(text.size(), left));
    for (const QChar c : text) {
        if (clean.size() >= left) {
            break;
        }
        clean.append(c.category() == QChar::Other_Control ? QChar(u' ') : c);
    }
    left -= static_cast<int>(clean.size());
    return clean;
}

QJsonArray runs(const QJsonValue& stored, int& left)
{
    QJsonArray result;
    for (const QJsonValue& value : stored.toArray()) {
        const QJsonObject in = value.toObject();
        const QString text = runText(in.value(key(b::kText)).toString(), left);
        if (text.isEmpty()) {
            continue;
        }
        QJsonObject run{{key(b::kText), text}};
        for (const char* flag : {b::kBold, b::kItalic, b::kUnderline}) {
            if (in.value(key(flag)).toBool(false)) {
                run.insert(key(flag), true);
            }
        }
        if (in.value(key(b::kSize)).isDouble()) {
            const int size = std::clamp(in.value(key(b::kSize)).toInt(100), 25, 400);
            if (size != 100) {
                run.insert(key(b::kSize), size);
            }
        }
        if (colorPattern().match(in.value(key(b::kColor)).toString()).hasMatch()) {
            run.insert(key(b::kColor), in.value(key(b::kColor)).toString().toLower());
        }
        result.append(run);
    }
    return result;
}

QJsonObject block(const char* type, QJsonArray first, QJsonArray second = {})
{
    QJsonObject result{{key(b::kType), QLatin1String(type)}, {key(b::kAlign), QStringLiteral("center")},
                       {key(b::kRuns), first}};
    if (QLatin1String(type) == QLatin1String("pair")) {
        result.insert(key(b::kRuns2), second);
    }
    return result;
}

QJsonArray plain(const QString& text, bool bold = false, int size = 100)
{
    QJsonObject run{{key(b::kText), text}};
    if (bold) {
        run.insert(key(b::kBold), true);
    }
    if (size != 100) {
        run.insert(key(b::kSize), size);
    }
    return {run};
}

} // namespace

const QStringList& textKinds()
{
    static const QStringList kKinds = {
        QStringLiteral("ticker"), QStringLiteral("highlight"), QStringLiteral("lower_third"),
        QStringLiteral("plain"),  QStringLiteral("timer"),     QStringLiteral("countdown"),
        QStringLiteral("clock"),  QStringLiteral("credits"),
    };
    return kKinds;
}

QJsonObject defaultTextSettings(const QString& kind)
{
    QJsonObject s{
        {key(t::kKind), textKinds().contains(kind) ? kind : QStringLiteral("plain")},
        {key(t::kText), QStringLiteral("Text")},
        {key(t::kSubtitle), QString()},
        {key(t::kEndText), QString()},
        {key(t::kSeparator), QStringLiteral("•")},
        {key(t::kSpeed), 160},
        {key(t::kDirection), QStringLiteral("left")},
        {key(t::kCountTo), QStringLiteral("duration")},
        {key(t::kDuration), 300},
        {key(t::kTargetTime), QStringLiteral("09:00")},
        {key(t::kSeconds), true},
        {key(t::kDate), false},
        {key(t::kDateLanguage), QStringLiteral("system")},
        {key(t::kFont), QString()},
        {key(t::kSize), 72},
        {key(t::kBold), true},
        {key(t::kColor), QStringLiteral("#ffffff")},
        {key(t::kAccent), QStringLiteral("#d32f2f")},
        {key(t::kShadow), false},
        {key(t::kAlign), QStringLiteral("center")},
        {key(t::kPosition), QStringLiteral("middle-center")},
        {key(t::kPosX), 5000},
        {key(t::kPosY), 5000},
        {key(t::kMargin), 60},
        {key(t::kBackground), QStringLiteral("color")},
        {key(t::kBackColor), QStringLiteral("#101820")},
        {key(t::kOpacity), 85},
        {key(t::kBackFile), QString()},
        {key(t::kAnimation), QStringLiteral("fade")},
        {key(t::kCredits), QJsonArray()},
        {key(t::kWidth), 60},
        {key(t::kColumn), QStringLiteral("center")},
    };
    const auto set = [&s](std::initializer_list<std::pair<const char*, QJsonValue>> values) {
        for (const auto& [name, value] : values) {
            s.insert(key(name), value);
        }
    };
    if (kind == QStringLiteral("ticker")) {
        set({{t::kText, QStringLiteral("First news item\nSecond news item")}, {t::kSize, 44},
             {t::kPosition, QStringLiteral("bottom-center")}, {t::kMargin, 0},
             {t::kAnimation, QStringLiteral("slide")}});
    } else if (kind == QStringLiteral("highlight")) {
        set({{t::kText, QStringLiteral("BREAKING NEWS")}, {t::kSubtitle, QStringLiteral("What viewers should know")},
             {t::kSize, 56}, {t::kAlign, QStringLiteral("left")}, {t::kPosition, QStringLiteral("bottom-left")},
             {t::kAnimation, QStringLiteral("slide")}});
    } else if (kind == QStringLiteral("lower_third")) {
        set({{t::kText, QStringLiteral("Name")}, {t::kSubtitle, QStringLiteral("Title")}, {t::kSize, 56},
             {t::kAlign, QStringLiteral("left")}, {t::kPosition, QStringLiteral("bottom-left")},
             {t::kAccent, QStringLiteral("#3d8bff")}, {t::kAnimation, QStringLiteral("slide")}});
    } else if (kind == QStringLiteral("timer") || kind == QStringLiteral("countdown")) {
        set({{t::kText, QString()}, {t::kSize, 120}});
    } else if (kind == QStringLiteral("credits")) {
        set({{t::kText, QString()}, {t::kSize, 44}, {t::kBold, false}, {t::kShadow, true},
             {t::kSpeed, 60}, {t::kBackground, QStringLiteral("none")}, {t::kOpacity, 60},
             {t::kAnimation, QStringLiteral("none")},
             {t::kCredits, QJsonArray{block("heading", plain(QStringLiteral("Thank you"), true, 150)),
                                      block("line", {}),
                                      block("pair", plain(QStringLiteral("Director")), plain(QStringLiteral("Name"))),
                                      block("pair", plain(QStringLiteral("Camera")), plain(QStringLiteral("Name")))}}});
    } else if (kind == QStringLiteral("clock")) {
        set({{t::kText, QString()}, {t::kSize, 64}, {t::kPosition, QStringLiteral("top-right")}});
    }
    return s;
}

QJsonObject textSettings(const InputDefinition& input)
{
    const QJsonObject& stored = input.settings;
    QJsonObject s = defaultTextSettings(stored.value(key(t::kKind)).toString());
    static const QRegularExpression kTimePattern(QStringLiteral("^([01][0-9]|2[0-3]):[0-5][0-9]$"));

    for (const char* name : {t::kText, t::kSubtitle, t::kEndText, t::kSeparator, t::kFont, t::kBackFile}) {
        if (stored.value(key(name)).isString()) {
            s.insert(key(name), stored.value(key(name)).toString().left(kMaxTextLength));
        }
    }
    for (const char* name : {t::kSeconds, t::kDate, t::kBold, t::kShadow}) {
        if (stored.value(key(name)).isBool()) {
            s.insert(key(name), stored.value(key(name)));
        }
    }
    for (const char* name : {t::kColor, t::kAccent, t::kBackColor}) {
        if (colorPattern().match(stored.value(key(name)).toString()).hasMatch()) {
            s.insert(key(name), stored.value(key(name)));
        }
    }
    if (kTimePattern.match(stored.value(key(t::kTargetTime)).toString()).hasMatch()) {
        s.insert(key(t::kTargetTime), stored.value(key(t::kTargetTime)));
    }
    for (const Range& range : kRanges) {
        if (stored.value(key(range.key)).isDouble()) {
            s.insert(key(range.key), std::clamp(stored.value(key(range.key)).toInt(range.low), range.low, range.high));
        }
    }
    for (const Choice& choice : choices()) {
        if (choice.values.contains(stored.value(key(choice.key)).toString())) {
            s.insert(key(choice.key), stored.value(key(choice.key)));
        }
    }
    if (stored.value(key(t::kCredits)).isArray()) {
        s.insert(key(t::kCredits), creditsBlocks(stored.value(key(t::kCredits))));
    }
    return s;
}

QJsonArray creditsBlocks(const QJsonValue& stored)
{
    static const QStringList kTypes = {QStringLiteral("line"), QStringLiteral("heading"), QStringLiteral("pair")};
    static const QStringList kAligns = {QStringLiteral("left"), QStringLiteral("center"), QStringLiteral("right")};
    QJsonArray result;
    int left = kMaxCreditsLength;
    for (const QJsonValue& value : stored.toArray()) {
        if (result.size() >= kMaxCreditsBlocks) {
            break;
        }
        const QJsonObject in = value.toObject();
        const QString type = in.value(key(b::kType)).toString();
        if (!kTypes.contains(type)) {
            continue;
        }
        const QString align = in.value(key(b::kAlign)).toString();
        // A pair is always in two columns about the middle.
        const bool aligned = kAligns.contains(align) && type != QStringLiteral("pair");
        QJsonObject out{{key(b::kType), type},
                        {key(b::kAlign), aligned ? align : QStringLiteral("center")},
                        {key(b::kRuns), runs(in.value(key(b::kRuns)), left)}};
        if (type == QStringLiteral("pair")) {
            out.insert(key(b::kRuns2), runs(in.value(key(b::kRuns2)), left));
        }
        result.append(out);
    }
    return result;
}

bool isCredits(const InputDefinition& input)
{
    return input.type == InputType::Text &&
           input.settings.value(key(t::kKind)).toString() == QStringLiteral("credits");
}

bool hasKnownTextKind(const InputDefinition& input)
{
    return input.type == InputType::Text && textKinds().contains(input.settings.value(key(t::kKind)).toString());
}

bool isTextFromNewerVersion(const InputDefinition& input)
{
    const QJsonValue kind = input.settings.value(key(t::kKind));
    return input.type == InputType::Text && kind.isString() && !kind.toString().trimmed().isEmpty() &&
           !textKinds().contains(kind.toString());
}

core::Result<void> validateTextSettings(const InputDefinition& input)
{
    if (!textKinds().contains(input.settings.value(key(t::kKind)).toString())) {
        return makeError(ErrorCode::InvalidArgument, kModule,
                         QStringLiteral("Text input '%1' has an unknown kind.").arg(input.name));
    }
    for (const char* name : {t::kText, t::kSubtitle, t::kEndText, t::kSeparator}) {
        if (input.settings.value(key(name)).toString().size() > kMaxTextLength) {
            return makeError(ErrorCode::InvalidArgument, kModule,
                             QStringLiteral("The text of input '%1' is longer than %2 characters.")
                                 .arg(input.name).arg(kMaxTextLength),
                             QStringLiteral("Shorten the text."));
        }
    }
    return {};
}

} // namespace fusion::application
