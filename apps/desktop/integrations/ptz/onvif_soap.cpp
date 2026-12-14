#include "ptz/onvif_soap.h"

#include <QCryptographicHash>
#include <QStringList>
#include <QTimeZone>
#include <QXmlStreamReader>

#include <algorithm>
#include <cmath>

namespace fusion::ptz::onvif {

namespace {

// A small element tree by local names (namespaces differ between cameras).
struct XmlNode {
    QString name;
    QString text;
    std::vector<XmlNode> children;

    [[nodiscard]] const XmlNode* child(const QString& childName) const
    {
        for (const XmlNode& node : children) {
            if (node.name == childName) {
                return &node;
            }
        }
        return nullptr;
    }
    [[nodiscard]] const XmlNode* at(const QStringList& path) const
    {
        const XmlNode* node = this;
        for (const QString& part : path) {
            node = node->child(part);
            if (!node) {
                return nullptr;
            }
        }
        return node;
    }
    // First element with this name anywhere below, depth first.
    [[nodiscard]] const XmlNode* find(const QString& wanted) const
    {
        for (const XmlNode& node : children) {
            if (node.name == wanted) {
                return &node;
            }
            if (const XmlNode* found = node.find(wanted)) {
                return found;
            }
        }
        return nullptr;
    }
};

XmlNode parseTree(const QByteArray& xml)
{
    XmlNode root;
    std::vector<XmlNode*> stack{&root};
    QXmlStreamReader reader(xml);
    while (!reader.atEnd() && !reader.hasError()) {
        reader.readNext();
        if (reader.isStartElement()) {
            stack.back()->children.push_back({reader.name().toString(), {}, {}});
            stack.push_back(&stack.back()->children.back());
        } else if (reader.isCharacters() && !reader.isWhitespace()) {
            stack.back()->text += reader.text().toString().trimmed();
        } else if (reader.isEndElement() && stack.size() > 1) {
            stack.pop_back();
        }
    }
    return root;
}

std::optional<double> numberAt(const XmlNode* node)
{
    if (!node || node->text.isEmpty()) {
        return std::nullopt;
    }
    bool ok = false;
    const double value = node->text.toDouble(&ok);
    return ok ? std::optional<double>(value) : std::nullopt;
}

// Where a setting lives: its path in ImagingSettings and its options in ImagingOptions.
struct ImagingField {
    const char* key;
    QStringList setting;
    QStringList options; // range: element with Min and Max; choice: repeated element
    bool choice = false;
};

const std::vector<ImagingField>& imagingFields()
{
    namespace k = image_settings;
    static const std::vector<ImagingField> fields{
        {k::kBrightness, {QStringLiteral("Brightness")}, {QStringLiteral("Brightness")}},
        {k::kContrast, {QStringLiteral("Contrast")}, {QStringLiteral("Contrast")}},
        {k::kSaturation, {QStringLiteral("ColorSaturation")}, {QStringLiteral("ColorSaturation")}},
        {k::kSharpness, {QStringLiteral("Sharpness")}, {QStringLiteral("Sharpness")}},
        {k::kWhiteBalance, {QStringLiteral("WhiteBalance"), QStringLiteral("Mode")},
         {QStringLiteral("WhiteBalance"), QStringLiteral("Mode")}, true},
        {k::kRedGain, {QStringLiteral("WhiteBalance"), QStringLiteral("CrGain")},
         {QStringLiteral("WhiteBalance"), QStringLiteral("YrGain")}},
        {k::kBlueGain, {QStringLiteral("WhiteBalance"), QStringLiteral("CbGain")},
         {QStringLiteral("WhiteBalance"), QStringLiteral("YbGain")}},
        {k::kExposure, {QStringLiteral("Exposure"), QStringLiteral("Mode")},
         {QStringLiteral("Exposure"), QStringLiteral("Mode")}, true},
        {k::kExposureTime, {QStringLiteral("Exposure"), QStringLiteral("ExposureTime")},
         {QStringLiteral("Exposure"), QStringLiteral("ExposureTime")}},
        {k::kGain, {QStringLiteral("Exposure"), QStringLiteral("Gain")},
         {QStringLiteral("Exposure"), QStringLiteral("Gain")}},
        {k::kIris, {QStringLiteral("Exposure"), QStringLiteral("Iris")},
         {QStringLiteral("Exposure"), QStringLiteral("Iris")}},
        {k::kBacklight, {QStringLiteral("BacklightCompensation"), QStringLiteral("Mode")},
         {QStringLiteral("BacklightCompensation"), QStringLiteral("Mode")}, true},
        {k::kBacklightLevel, {QStringLiteral("BacklightCompensation"), QStringLiteral("Level")},
         {QStringLiteral("BacklightCompensation"), QStringLiteral("Level")}},
        {k::kWideDynamicRange, {QStringLiteral("WideDynamicRange"), QStringLiteral("Mode")},
         {QStringLiteral("WideDynamicRange"), QStringLiteral("Mode")}, true},
        {k::kWideDynamicRangeLevel, {QStringLiteral("WideDynamicRange"), QStringLiteral("Level")},
         {QStringLiteral("WideDynamicRange"), QStringLiteral("Level")}},
        {k::kDayNight, {QStringLiteral("IrCutFilter")}, {QStringLiteral("IrCutFilterModes")}, true},
        {k::kFocus, {QStringLiteral("Focus"), QStringLiteral("AutoFocusMode")},
         {QStringLiteral("Focus"), QStringLiteral("AutoFocusModes")}, true},
    };
    return fields;
}

// The order of the groups' elements in the ONVIF schema (tt:ImagingSettings20).
QStringList schemaOrder(const QString& group)
{
    if (group == QLatin1String("Exposure")) {
        return {QStringLiteral("Mode"), QStringLiteral("Priority"), QStringLiteral("Window"),
                QStringLiteral("MinExposureTime"), QStringLiteral("MaxExposureTime"),
                QStringLiteral("MinGain"), QStringLiteral("MaxGain"), QStringLiteral("MinIris"),
                QStringLiteral("MaxIris"), QStringLiteral("ExposureTime"), QStringLiteral("Gain"),
                QStringLiteral("Iris")};
    }
    if (group == QLatin1String("Focus")) {
        return {QStringLiteral("AutoFocusMode"), QStringLiteral("DefaultSpeed"), QStringLiteral("NearLimit"),
                QStringLiteral("FarLimit")};
    }
    if (group == QLatin1String("WhiteBalance")) {
        return {QStringLiteral("Mode"), QStringLiteral("CrGain"), QStringLiteral("CbGain")};
    }
    return {QStringLiteral("Mode"), QStringLiteral("Level")};
}

QString formatValue(const QVariant& value)
{
    if (value.typeId() == QMetaType::QString) {
        return value.toString().toHtmlEscaped();
    }
    const double number = value.toDouble();
    return std::abs(number - std::round(number)) < 1e-9 ? QString::number(static_cast<qint64>(std::round(number)))
                                                         : QString::number(number, 'g', 8);
}

bool isAddressLiteral(const QString& host)
{
    return !QHostAddress(host).isNull();
}

} // namespace

QString passwordDigest(const QByteArray& nonce, const QString& created, const QString& password)
{
    QCryptographicHash hash(QCryptographicHash::Sha1);
    hash.addData(nonce);
    hash.addData(created.toUtf8());
    hash.addData(password.toUtf8());
    return QString::fromLatin1(hash.result().toBase64());
}

QString soapTimestamp(const QDateTime& time)
{
    return time.toUTC().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ssZ"));
}

QByteArray envelope(const QString& body, const QString& username, const QString& password,
                    const QDateTime& created, const QByteArray& nonce)
{
    QString header;
    if (!username.isEmpty()) {
        const QString createdText = soapTimestamp(created);
        header = QStringLiteral(
                     "<s:Header><wsse:Security s:mustUnderstand=\"1\" "
                     "xmlns:wsse=\"http://docs.oasis-open.org/wss/2004/01/"
                     "oasis-200401-wss-wssecurity-secext-1.0.xsd\" "
                     "xmlns:wsu=\"http://docs.oasis-open.org/wss/2004/01/"
                     "oasis-200401-wss-wssecurity-utility-1.0.xsd\">"
                     "<wsse:UsernameToken><wsse:Username>%1</wsse:Username>"
                     "<wsse:Password Type=\"http://docs.oasis-open.org/wss/2004/01/"
                     "oasis-200401-wss-username-token-profile-1.0#PasswordDigest\">%2"
                     "</wsse:Password>"
                     "<wsse:Nonce EncodingType=\"http://docs.oasis-open.org/wss/2004/01/"
                     "oasis-200401-wss-soap-message-security-1.0#Base64Binary\">%3</wsse:Nonce>"
                     "<wsu:Created>%4</wsu:Created></wsse:UsernameToken></wsse:Security>"
                     "</s:Header>")
                     .arg(username.toHtmlEscaped(), passwordDigest(nonce, createdText, password),
                          QString::fromLatin1(nonce.toBase64()), createdText);
    }
    const QString text =
        QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                       "<s:Envelope xmlns:s=\"%1\" xmlns:tds=\"%2\" xmlns:trt=\"%3\" "
                       "xmlns:tptz=\"%4\" xmlns:timg=\"%5\" xmlns:tt=\"%6\">%7<s:Body>%8</s:Body>"
                       "</s:Envelope>")
            .arg(QLatin1String(kNsSoap), QLatin1String(kNsDevice), QLatin1String(kNsMedia),
                 QLatin1String(kNsPtz), QLatin1String(kNsImaging), QLatin1String(kNsSchema), header,
                 body);
    return text.toUtf8();
}

QUrl deviceServiceUrl(const QString& address)
{
    const QString trimmed = address.trimmed();
    if (trimmed.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive) ||
        trimmed.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive)) {
        QUrl url(trimmed);
        if (url.path().isEmpty() || url.path() == QStringLiteral("/")) {
            url.setPath(QStringLiteral("/onvif/device_service"));
        }
        return url;
    }
    return QUrl(QStringLiteral("http://%1/onvif/device_service").arg(trimmed));
}

QString number(double value)
{
    return QString::number(value, 'g', 4);
}

std::optional<QString> firstText(const QByteArray& xml, const QString& localName)
{
    QXmlStreamReader reader(xml);
    while (!reader.atEnd() && !reader.hasError()) {
        reader.readNext();
        if (reader.isStartElement() && reader.name() == localName) {
            return reader.readElementText(QXmlStreamReader::IncludeChildElements).trimmed();
        }
    }
    return std::nullopt;
}

std::optional<QString> childText(const QByteArray& xml, const QString& parent, const QString& child)
{
    QXmlStreamReader reader(xml);
    int insideDepth = -1;
    int depth = 0;
    while (!reader.atEnd() && !reader.hasError()) {
        reader.readNext();
        if (reader.isStartElement()) {
            ++depth;
            if (insideDepth < 0 && reader.name() == parent) {
                insideDepth = depth;
            } else if (insideDepth >= 0 && reader.name() == child) {
                return reader.readElementText(QXmlStreamReader::IncludeChildElements).trimmed();
            }
        } else if (reader.isEndElement()) {
            if (depth == insideDepth) {
                insideDepth = -1;
            }
            --depth;
        }
    }
    return std::nullopt;
}

std::optional<QString> faultReason(const QByteArray& xml)
{
    if (!firstText(xml, QStringLiteral("Fault"))) {
        return std::nullopt;
    }
    if (auto reason = childText(xml, QStringLiteral("Reason"), QStringLiteral("Text"))) {
        return reason;
    }
    if (auto reason = firstText(xml, QStringLiteral("faultstring"))) {
        return reason;
    }
    return QStringLiteral("The camera refused the request.");
}

std::optional<QDateTime> parseSystemTime(const QByteArray& xml)
{
    QXmlStreamReader reader(xml);
    bool inUtc = false;
    int year = 0, month = 0, day = 0, hour = -1, minute = -1, second = -1;
    while (!reader.atEnd() && !reader.hasError()) {
        reader.readNext();
        if (reader.isStartElement()) {
            const auto name = reader.name();
            if (name == QStringLiteral("UTCDateTime")) {
                inUtc = true;
            } else if (inUtc) {
                const auto value = [&]() { return reader.readElementText().trimmed().toInt(); };
                if (name == QStringLiteral("Year")) {
                    year = value();
                } else if (name == QStringLiteral("Month")) {
                    month = value();
                } else if (name == QStringLiteral("Day")) {
                    day = value();
                } else if (name == QStringLiteral("Hour")) {
                    hour = value();
                } else if (name == QStringLiteral("Minute")) {
                    minute = value();
                } else if (name == QStringLiteral("Second")) {
                    second = value();
                }
            }
        } else if (reader.isEndElement() && reader.name() == QStringLiteral("UTCDateTime")) {
            break;
        }
    }
    const QDateTime time(QDate(year, month, day), QTime(hour, minute, second), QTimeZone::UTC);
    if (!time.isValid()) {
        return std::nullopt;
    }
    return time;
}

Services parseCapabilities(const QByteArray& xml)
{
    Services services;
    QXmlStreamReader reader(xml);
    QStringList path;
    while (!reader.atEnd() && !reader.hasError()) {
        reader.readNext();
        if (reader.isStartElement()) {
            if (reader.name() == QStringLiteral("XAddr") && !path.isEmpty()) {
                const QString section = path.last();
                const QUrl url(reader.readElementText().trimmed());
                if (section == QStringLiteral("Media") && services.media.isEmpty()) {
                    services.media = url;
                } else if (section == QStringLiteral("PTZ") && services.ptz.isEmpty()) {
                    services.ptz = url;
                } else if (section == QStringLiteral("Imaging") && services.imaging.isEmpty()) {
                    services.imaging = url;
                }
                continue; // readElementText consumed the end element
            }
            path.append(reader.name().toString());
        } else if (reader.isEndElement() && !path.isEmpty()) {
            path.removeLast();
        }
    }
    return services;
}

std::vector<Profile> parseProfiles(const QByteArray& xml)
{
    std::vector<Profile> profiles;
    QXmlStreamReader reader(xml);
    int profileDepth = -1;
    int depth = 0;
    QStringList path;
    while (!reader.atEnd() && !reader.hasError()) {
        reader.readNext();
        if (reader.isStartElement()) {
            ++depth;
            const QString name = reader.name().toString();
            if (profileDepth < 0 && name == QStringLiteral("Profiles")) {
                profileDepth = depth;
                Profile profile;
                profile.token = reader.attributes().value(QStringLiteral("token")).toString();
                profiles.push_back(profile);
            } else if (profileDepth >= 0) {
                Profile& profile = profiles.back();
                if (name == QStringLiteral("PTZConfiguration")) {
                    profile.hasPtz = true;
                } else if (name == QStringLiteral("Name") && depth == profileDepth + 1) {
                    profile.name = reader.readElementText().trimmed();
                    --depth;
                    continue;
                } else if (name == QStringLiteral("SourceToken") && !path.isEmpty() &&
                           path.last() == QStringLiteral("VideoSourceConfiguration")) {
                    profile.videoSourceToken = reader.readElementText().trimmed();
                    --depth;
                    continue;
                }
            }
            path.append(name);
        } else if (reader.isEndElement()) {
            if (depth == profileDepth) {
                profileDepth = -1;
            }
            --depth;
            if (!path.isEmpty()) {
                path.removeLast();
            }
        }
    }
    return profiles;
}

std::vector<Preset> parsePresets(const QByteArray& xml)
{
    std::vector<Preset> presets;
    QXmlStreamReader reader(xml);
    bool inPreset = false;
    while (!reader.atEnd() && !reader.hasError()) {
        reader.readNext();
        if (reader.isStartElement()) {
            if (reader.name() == QStringLiteral("Preset")) {
                inPreset = true;
                presets.push_back(
                    {reader.attributes().value(QStringLiteral("token")).toString(), QString()});
            } else if (inPreset && reader.name() == QStringLiteral("Name")) {
                presets.back().name = reader.readElementText().trimmed();
            }
        } else if (reader.isEndElement() && reader.name() == QStringLiteral("Preset")) {
            inPreset = false;
        }
    }
    std::erase_if(presets, [](const Preset& preset) { return preset.token.isEmpty(); });
    return presets;
}

std::vector<ProbeMatch> parseProbeMatches(const QByteArray& xml)
{
    std::vector<ProbeMatch> matches;
    QXmlStreamReader reader(xml);
    bool inMatch = false;
    while (!reader.atEnd() && !reader.hasError()) {
        reader.readNext();
        if (reader.isStartElement()) {
            if (reader.name() == QStringLiteral("ProbeMatch")) {
                inMatch = true;
                matches.emplace_back();
            } else if (inMatch && reader.name() == QStringLiteral("XAddrs")) {
                matches.back().xaddrs =
                    reader.readElementText().simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
            } else if (inMatch && reader.name() == QStringLiteral("Types")) {
                matches.back().types = reader.readElementText().simplified();
            } else if (inMatch && reader.name() == QStringLiteral("Scopes")) {
                const QStringList scopes =
                    reader.readElementText().simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
                for (const QString& scope : scopes) {
                    const auto valueOf = [&](const QString& prefix) {
                        return QUrl::fromPercentEncoding(scope.mid(prefix.size()).toUtf8());
                    };
                    const QString namePrefix = QStringLiteral("onvif://www.onvif.org/name/");
                    const QString hardwarePrefix = QStringLiteral("onvif://www.onvif.org/hardware/");
                    if (scope.startsWith(namePrefix)) {
                        matches.back().name = valueOf(namePrefix);
                    } else if (scope.startsWith(hardwarePrefix)) {
                        matches.back().hardware = valueOf(hardwarePrefix);
                    }
                }
            }
        } else if (reader.isEndElement() && reader.name() == QStringLiteral("ProbeMatch")) {
            inMatch = false;
        }
    }
    std::erase_if(matches, [](const ProbeMatch& match) { return match.xaddrs.isEmpty(); });
    return matches;
}

QUrl onDeviceHost(const QUrl& address, const QUrl& device)
{
    if (!address.isValid() || address.host().isEmpty() || device.host().isEmpty() ||
        address.host().compare(device.host(), Qt::CaseInsensitive) == 0 || isAddressLiteral(address.host())) {
        return address;
    }
    QUrl moved = address;
    moved.setHost(device.host());
    return moved;
}

bool isVideoDevice(const ProbeMatch& match)
{
    return match.types.isEmpty() || match.types.contains(QStringLiteral("NetworkVideoTransmitter"));
}

QString reachableXAddr(const ProbeMatch& match, const QHostAddress& sender)
{
    const auto isHttp = [](const QString& x) {
        return x.startsWith(QStringLiteral("http://")) && !x.contains(QLatin1Char('['));
    };
    for (const QString& xaddr : match.xaddrs) {
        const QUrl url(xaddr);
        if (isHttp(xaddr) && QHostAddress(url.host()).protocol() == QAbstractSocket::IPv4Protocol) {
            return xaddr;
        }
    }
    const auto http = std::find_if(match.xaddrs.begin(), match.xaddrs.end(), isHttp);
    if (http == match.xaddrs.end()) {
        return match.xaddrs.isEmpty() ? QString() : match.xaddrs.front();
    }
    QUrl url(*http);
    bool ok = false;
    const QHostAddress ipv4(sender.toIPv4Address(&ok));
    if (!isAddressLiteral(url.host()) && ok) {
        url.setHost(ipv4.toString());
    }
    return url.toString();
}

std::vector<PtzImageSetting> parseImaging(const QByteArray& settingsXml, const QByteArray& optionsXml)
{
    const XmlNode settingsTree = parseTree(settingsXml);
    const XmlNode optionsTree = parseTree(optionsXml);
    const XmlNode* settings = settingsTree.find(QStringLiteral("ImagingSettings"));
    const XmlNode* options = optionsTree.find(QStringLiteral("ImagingOptions"));
    std::vector<PtzImageSetting> result;
    if (!settings) {
        return result;
    }
    for (const ImagingField& field : imagingFields()) {
        const XmlNode* current = settings->at(field.setting);
        if (!current) {
            continue;
        }
        PtzImageSetting setting;
        setting.key = QLatin1String(field.key);
        if (field.choice) {
            setting.choice = current->text;
            if (options) {
                const QStringList parentPath = field.options.mid(0, field.options.size() - 1);
                const XmlNode* parent = parentPath.isEmpty() ? options : options->at(parentPath);
                if (parent) {
                    for (const XmlNode& node : parent->children) {
                        if (node.name == field.options.last() && !node.text.isEmpty() &&
                            !setting.choices.contains(node.text)) {
                            setting.choices.append(node.text);
                        }
                    }
                }
            }
            if (setting.choices.isEmpty() && setting.key == QLatin1String(image_settings::kFocus)) {
                setting.choices = {QStringLiteral("AUTO"), QStringLiteral("MANUAL")};
            }
            if (setting.choice.isEmpty() || setting.choices.size() < 2) {
                continue;
            }
            if (!setting.choices.contains(setting.choice)) {
                setting.choices.prepend(setting.choice);
            }
        } else {
            const XmlNode* limits = options ? options->at(field.options) : nullptr;
            const auto value = numberAt(current);
            const auto min = limits ? numberAt(limits->child(QStringLiteral("Min"))) : std::nullopt;
            const auto max = limits ? numberAt(limits->child(QStringLiteral("Max"))) : std::nullopt;
            if (!value || !min || !max || *max <= *min) {
                continue;
            }
            setting.min = *min;
            setting.max = *max;
            setting.value = std::clamp(*value, *min, *max);
        }
        result.push_back(std::move(setting));
    }
    return result;
}

std::optional<QString> imagingChange(const QByteArray& settingsXml, const QString& key, const QVariant& value)
{
    const auto field = std::find_if(imagingFields().begin(), imagingFields().end(),
                                    [&](const ImagingField& f) { return key == QLatin1String(f.key); });
    if (field == imagingFields().end()) {
        return std::nullopt;
    }
    const QString text = formatValue(value);
    if (field->setting.size() == 1) {
        return QStringLiteral("<tt:%1>%2</tt:%1>").arg(field->setting.front(), text);
    }
    const QString group = field->setting.front();
    const QString changed = field->setting.last();
    // The group's simple elements as the camera reported them, with the change.
    const XmlNode tree = parseTree(settingsXml);
    const XmlNode* settings = tree.find(QStringLiteral("ImagingSettings"));
    const XmlNode* current = settings ? settings->child(group) : nullptr;
    const QStringList order = schemaOrder(group);
    QString body;
    bool written = false;
    for (const QString& name : order) {
        QString valueText;
        if (name == changed) {
            valueText = text;
            written = true;
        } else if (const XmlNode* node = current ? current->child(name) : nullptr;
                   node && node->children.empty() && !node->text.isEmpty()) {
            valueText = node->text.toHtmlEscaped();
        } else {
            continue;
        }
        body += QStringLiteral("<tt:%1>%2</tt:%1>").arg(name, valueText);
    }
    if (!written) {
        body += QStringLiteral("<tt:%1>%2</tt:%1>").arg(changed, text);
    }
    return QStringLiteral("<tt:%1>%2</tt:%1>").arg(group, body);
}

QByteArray probeMessage(const QString& messageId)
{
    return QStringLiteral(
               "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
               "<e:Envelope xmlns:e=\"http://www.w3.org/2003/05/soap-envelope\" "
               "xmlns:w=\"http://schemas.xmlsoap.org/ws/2004/08/addressing\" "
               "xmlns:d=\"http://schemas.xmlsoap.org/ws/2005/04/discovery\" "
               "xmlns:dn=\"http://www.onvif.org/ver10/network/wsdl\">"
               "<e:Header><w:MessageID>%1</w:MessageID>"
               "<w:To e:mustUnderstand=\"true\">urn:schemas-xmlsoap-org:ws:2005:04:discovery</w:To>"
               "<w:Action e:mustUnderstand=\"true\">"
               "http://schemas.xmlsoap.org/ws/2005/04/discovery/Probe</w:Action></e:Header>"
               "<e:Body><d:Probe><d:Types>dn:NetworkVideoTransmitter</d:Types></d:Probe></e:Body>"
               "</e:Envelope>")
        .arg(messageId)
        .toUtf8();
}

} // namespace fusion::ptz::onvif
