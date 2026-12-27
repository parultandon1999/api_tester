#include "core/grpc_client.hpp"

#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <curl/curl.h>

#include <cstring>

namespace core {

namespace {

// Protobuf varint / zigzag helpers
void appendVarint(QByteArray& out, quint64 v) {
    while (v >= 0x80) {
        out.append(static_cast<char>((v & 0x7F) | 0x80));
        v >>= 7;
    }
    out.append(static_cast<char>(v));
}

bool readVarint(const QByteArray& buf, int& pos, int end, quint64* out) {
    quint64 result = 0;
    int shift = 0;
    while (pos < end && shift < 64) {
        const unsigned char b = static_cast<unsigned char>(buf[pos++]);
        result |= (static_cast<quint64>(b & 0x7F) << shift);
        if ((b & 0x80) == 0) {
            if (out) *out = result;
            return true;
        }
        shift += 7;
    }
    return false;
}

quint64 zigzagEncode(qint64 v) {
    return (static_cast<quint64>(v) << 1) ^ static_cast<quint64>(v >> 63);
}

qint64 zigzagDecode(quint64 v) {
    return static_cast<qint64>((v >> 1) ^ -(static_cast<qint64>(v & 1)));
}

void appendKey(QByteArray& out, int fieldNum, int wireType) {
    appendVarint(out, (static_cast<quint64>(fieldNum) << 3) | static_cast<quint64>(wireType));
}

const ProtoMessage* findMsg(const ProtoSchema& schema, const QString& rawName) {
    if (auto it = schema.messages.constFind(rawName); it != schema.messages.constEnd()) return &it.value();
    const QString shortName = rawName.section(QLatin1Char('.'), -1);
    if (auto it = schema.messages.constFind(shortName); it != schema.messages.constEnd()) return &it.value();
    return nullptr;
}

void encodeFieldValue(QByteArray& out, const ProtoSchema& schema, const ProtoField& f,
                      const QJsonValue& val, QString* errorOut) {
    const QString t = f.type;
    if (t == QLatin1String("string")) {
        const QByteArray u = val.toString().toUtf8();
        appendKey(out, f.number, 2);
        appendVarint(out, static_cast<quint64>(u.size()));
        out.append(u);
    } else if (t == QLatin1String("bytes")) {
        const QByteArray b = QByteArray::fromBase64(val.toString().toLatin1());
        appendKey(out, f.number, 2);
        appendVarint(out, static_cast<quint64>(b.size()));
        out.append(b);
    } else if (t == QLatin1String("bool")) {
        appendKey(out, f.number, 0);
        appendVarint(out, val.toBool() ? 1 : 0);
    } else if (t == QLatin1String("int32") || t == QLatin1String("int64")) {
        appendKey(out, f.number, 0);
        appendVarint(out, static_cast<quint64>(val.toInteger()));
    } else if (t == QLatin1String("uint32") || t == QLatin1String("uint64")) {
        appendKey(out, f.number, 0);
        appendVarint(out, static_cast<quint64>(val.toDouble()));
    } else if (t == QLatin1String("sint32") || t == QLatin1String("sint64")) {
        appendKey(out, f.number, 0);
        appendVarint(out, zigzagEncode(val.toInteger()));
    } else if (t == QLatin1String("double")) {
        double d = val.toDouble();
        char b[8];
        std::memcpy(b, &d, 8);
        appendKey(out, f.number, 1);
        out.append(b, 8);
    } else if (t == QLatin1String("float")) {
        float fl = static_cast<float>(val.toDouble());
        char b[4];
        std::memcpy(b, &fl, 4);
        appendKey(out, f.number, 5);
        out.append(b, 4);
    } else if (t == QLatin1String("fixed64") || t == QLatin1String("sfixed64")) {
        quint64 v = static_cast<quint64>(val.toInteger());
        char b[8];
        std::memcpy(b, &v, 8);
        appendKey(out, f.number, 1);
        out.append(b, 8);
    } else if (t == QLatin1String("fixed32") || t == QLatin1String("sfixed32")) {
        quint32 v = static_cast<quint32>(val.toInteger());
        char b[4];
        std::memcpy(b, &v, 4);
        appendKey(out, f.number, 5);
        out.append(b, 4);
    } else if (const auto* sub = findMsg(schema, t)) {
        const QString subJson = QString::fromUtf8(QJsonDocument(val.toObject()).toJson(QJsonDocument::Compact));
        const QByteArray subBytes = encodeJsonToProtobuf(schema, sub->name, subJson, errorOut);
        appendKey(out, f.number, 2);
        appendVarint(out, static_cast<quint64>(subBytes.size()));
        out.append(subBytes);
    } else {
        // Treat unknown types (e.g. enums) as varint integers
        appendKey(out, f.number, 0);
        appendVarint(out, static_cast<quint64>(val.toInteger()));
    }
}

QJsonObject decodeMsgObject(const ProtoSchema& schema, const ProtoMessage* msg,
                            const QByteArray& buf, int start, int end, QString* errorOut) {
    QJsonObject obj;
    QMap<int, ProtoField> byNum;
    if (msg) {
        for (const auto& f : msg->fields) byNum.insert(f.number, f);
    }

    int pos = start;
    while (pos < end) {
        quint64 key = 0;
        if (!readVarint(buf, pos, end, &key)) {
            if (errorOut) *errorOut = QStringLiteral("Truncated protobuf field key.");
            break;
        }
        const int fieldNum = static_cast<int>(key >> 3);
        const int wireType = static_cast<int>(key & 0x07);
        const bool known = byNum.contains(fieldNum);
        const ProtoField f = known ? byNum.value(fieldNum) : ProtoField{fieldNum, QStringLiteral("field_%1").arg(fieldNum), {}, false};

        QJsonValue decoded;
        if (wireType == 0) {
            quint64 v = 0;
            if (!readVarint(buf, pos, end, &v)) break;
            if (f.type == QLatin1String("bool")) decoded = (v != 0);
            else if (f.type == QLatin1String("sint32") || f.type == QLatin1String("sint64")) decoded = static_cast<qint64>(zigzagDecode(v));
            else decoded = static_cast<qint64>(v);
        } else if (wireType == 1) {
            if (pos + 8 > end) break;
            if (f.type == QLatin1String("double")) {
                double d = 0;
                std::memcpy(&d, buf.constData() + pos, 8);
                decoded = d;
            } else {
                quint64 v = 0;
                std::memcpy(&v, buf.constData() + pos, 8);
                decoded = static_cast<qint64>(v);
            }
            pos += 8;
        } else if (wireType == 2) {
            quint64 len = 0;
            if (!readVarint(buf, pos, end, &len) || pos + static_cast<int>(len) > end) break;
            const QByteArray slice = buf.mid(pos, static_cast<int>(len));
            pos += static_cast<int>(len);
            if (f.type == QLatin1String("bytes")) {
                decoded = QString::fromLatin1(slice.toBase64());
            } else if (f.type == QLatin1String("string")) {
                decoded = QString::fromUtf8(slice);
            } else if (const auto* sub = findMsg(schema, f.type)) {
                decoded = decodeMsgObject(schema, sub, slice, 0, slice.size(), errorOut);
            } else {
                decoded = QString::fromUtf8(slice);
            }
        } else if (wireType == 5) {
            if (pos + 4 > end) break;
            if (f.type == QLatin1String("float")) {
                float fl = 0;
                std::memcpy(&fl, buf.constData() + pos, 4);
                decoded = static_cast<double>(fl);
            } else {
                quint32 v = 0;
                std::memcpy(&v, buf.constData() + pos, 4);
                decoded = static_cast<qint64>(v);
            }
            pos += 4;
        } else {
            break;
        }

        if (f.repeated) {
            QJsonArray arr = obj.value(f.name).toArray();
            arr.append(decoded);
            obj.insert(f.name, arr);
        } else {
            obj.insert(f.name, decoded);
        }
    }
    return obj;
}

size_t writeBodyCb(char* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* out = static_cast<QByteArray*>(userdata);
    const size_t total = size * nmemb;
    out->append(ptr, static_cast<qsizetype>(total));
    return total;
}

size_t writeHeaderCb(char* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* hdrs = static_cast<QList<QPair<QString, QString>>*>(userdata);
    const size_t total = size * nmemb;
    const QString line = QString::fromUtf8(ptr, static_cast<qsizetype>(total)).trimmed();
    const int colon = line.indexOf(QLatin1Char(':'));
    if (colon > 0) {
        hdrs->append({line.left(colon).trimmed(), line.mid(colon + 1).trimmed()});
    }
    return total;
}

} // namespace

ProtoSchema parseProtoText(const QString& rawText) {
    ProtoSchema schema;
    // Strip // and /* */ comments
    QString clean = rawText;
    clean.remove(QRegularExpression(QStringLiteral(R"(/\*[\s\S]*?\*/)")));
    clean.remove(QRegularExpression(QStringLiteral(R"(//[^\n]*)")));

    static const QRegularExpression rePkg(QStringLiteral(R"(\bpackage\s+([A-Za-z_][A-Za-z0-9_.]*)\s*;)"));
    if (auto m = rePkg.match(clean); m.hasMatch()) schema.package = m.captured(1);

    // Parse messages (supports flat & top-level messages cleanly)
    static const QRegularExpression reMsgStart(QStringLiteral(R"(\bmessage\s+([A-Za-z_][A-Za-z0-9_]*)\s*\{)"));
    static const QRegularExpression reField(QStringLiteral(R"((repeated\s+|optional\s+|required\s+)?([A-Za-z_][A-Za-z0-9_.]*)\s+([A-Za-z_][A-Za-z0-9_]*)\s*=\s*(\d+)\s*(?:\[[^\]]*\])?\s*;)"));
    auto mit = reMsgStart.globalMatch(clean);
    while (mit.hasNext()) {
        const auto m = mit.next();
        const int braceStart = static_cast<int>(m.capturedEnd()) - 1;
        int depth = 0, end = braceStart;
        for (; end < clean.size(); ++end) {
            if (clean[end] == QLatin1Char('{')) ++depth;
            else if (clean[end] == QLatin1Char('}')) { if (--depth == 0) break; }
        }
        ProtoMessage msg;
        msg.name = m.captured(1);
        const QString body = clean.mid(braceStart + 1, end - braceStart - 1);
        auto fit = reField.globalMatch(body);
        while (fit.hasNext()) {
            const auto fm = fit.next();
            ProtoField f;
            f.repeated = fm.captured(1).trimmed() == QLatin1String("repeated");
            f.type = fm.captured(2);
            f.name = fm.captured(3);
            f.number = fm.captured(4).toInt();
            msg.fields.append(f);
        }
        schema.messages.insert(msg.name, msg);
    }

    // Parse services and rpc definitions
    static const QRegularExpression reSvcStart(QStringLiteral(R"(\bservice\s+([A-Za-z_][A-Za-z0-9_]*)\s*\{)"));
    static const QRegularExpression reRpc(QStringLiteral(R"(\brpc\s+([A-Za-z_][A-Za-z0-9_]*)\s*\(\s*(stream\s+)?([A-Za-z_][A-Za-z0-9_.]*)\s*\)\s*returns\s*\(\s*(stream\s+)?([A-Za-z_][A-Za-z0-9_.]*)\s*\))"));
    auto sit = reSvcStart.globalMatch(clean);
    while (sit.hasNext()) {
        const auto s = sit.next();
        const QString svcName = schema.package.isEmpty() ? s.captured(1) : (schema.package + QLatin1Char('.') + s.captured(1));
        const int braceStart = static_cast<int>(s.capturedEnd()) - 1;
        int depth = 0, end = braceStart;
        for (; end < clean.size(); ++end) {
            if (clean[end] == QLatin1Char('{')) ++depth;
            else if (clean[end] == QLatin1Char('}')) { if (--depth == 0) break; }
        }
        const QString body = clean.mid(braceStart + 1, end - braceStart - 1);
        auto rit = reRpc.globalMatch(body);
        while (rit.hasNext()) {
            const auto rm = rit.next();
            ProtoRpc rpc;
            rpc.service = svcName;
            rpc.name = rm.captured(1);
            rpc.clientStreaming = !rm.captured(2).trimmed().isEmpty();
            rpc.inputType = rm.captured(3);
            rpc.serverStreaming = !rm.captured(4).trimmed().isEmpty();
            rpc.outputType = rm.captured(5);
            schema.rpcs.append(rpc);
        }
    }

    if (schema.messages.isEmpty() && schema.rpcs.isEmpty()) {
        schema.parseErrors.append(QStringLiteral("No message or service definitions found in .proto text."));
    }
    return schema;
}

QString ProtoSchema::sampleJsonFor(const QString& messageName, int depth) const {
    if (depth > 3) return QStringLiteral("{}");
    const ProtoMessage* msg = findMsg(*this, messageName);
    if (!msg) return QStringLiteral("{}");
    QJsonObject obj;
    for (const auto& f : msg->fields) {
        QJsonValue sample;
        if (f.type == QLatin1String("string")) sample = QString();
        else if (f.type == QLatin1String("bytes")) sample = QString();
        else if (f.type == QLatin1String("bool")) sample = false;
        else if (f.type == QLatin1String("double") || f.type == QLatin1String("float")) sample = 0.0;
        else if (findMsg(*this, f.type)) {
            sample = QJsonDocument::fromJson(sampleJsonFor(f.type, depth + 1).toUtf8()).object();
        } else {
            sample = 0;
        }
        obj.insert(f.name, f.repeated ? QJsonValue(QJsonArray{sample}) : sample);
    }
    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Indented)).trimmed();
}

QByteArray encodeJsonToProtobuf(const ProtoSchema& schema, const QString& messageName,
                                const QString& jsonText, QString* errorOut) {
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonText.toUtf8(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) *errorOut = QStringLiteral("Invalid JSON payload: %1").arg(err.errorString());
        return {};
    }
    const ProtoMessage* msg = findMsg(schema, messageName);
    if (!msg) {
        if (errorOut) *errorOut = QStringLiteral("Message type not found in .proto: %1").arg(messageName);
        return {};
    }
    QByteArray out;
    const QJsonObject obj = doc.object();
    for (const auto& f : msg->fields) {
        if (!obj.contains(f.name)) continue;
        const QJsonValue v = obj.value(f.name);
        if (f.repeated && v.isArray()) {
            for (const auto& el : v.toArray()) encodeFieldValue(out, schema, f, el, errorOut);
        } else {
            encodeFieldValue(out, schema, f, v, errorOut);
        }
    }
    return out;
}

QString decodeProtobufToJson(const ProtoSchema& schema, const QString& messageName,
                             const QByteArray& wireBytes, QString* errorOut) {
    const ProtoMessage* msg = findMsg(schema, messageName);
    const QJsonObject obj = decodeMsgObject(schema, msg, wireBytes, 0, wireBytes.size(), errorOut);
    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Indented)).trimmed();
}

QByteArray frameGrpcMessage(const QByteArray& protoBytes) {
    QByteArray frame;
    frame.reserve(5 + protoBytes.size());
    frame.append('\x00'); // uncompressed
    const quint32 len = static_cast<quint32>(protoBytes.size());
    frame.append(static_cast<char>((len >> 24) & 0xFF));
    frame.append(static_cast<char>((len >> 16) & 0xFF));
    frame.append(static_cast<char>((len >> 8) & 0xFF));
    frame.append(static_cast<char>(len & 0xFF));
    frame.append(protoBytes);
    return frame;
}

bool unframeGrpcMessage(const QByteArray& frame, QByteArray* protoOut, bool* compressedOut) {
    if (frame.size() < 5) return false;
    const bool comp = frame[0] != '\x00';
    const quint32 len = (static_cast<quint32>(static_cast<unsigned char>(frame[1])) << 24) |
                        (static_cast<quint32>(static_cast<unsigned char>(frame[2])) << 16) |
                        (static_cast<quint32>(static_cast<unsigned char>(frame[3])) << 8) |
                        static_cast<quint32>(static_cast<unsigned char>(frame[4]));
    if (static_cast<quint64>(frame.size()) < 5ULL + len) return false;
    if (compressedOut) *compressedOut = comp;
    if (protoOut) *protoOut = frame.mid(5, static_cast<int>(len));
    return true;
}

GrpcResponse invokeGrpcUnary(
    const QString& endpointUrl,
    const QString& serviceAndMethodPath,
    const QByteArray& protoPayload,
    const QList<QPair<QString, QString>>& metadata,
    bool verifySsl,
    double timeoutSec) {
    GrpcResponse resp;
    QString base = endpointUrl.trimmed();
    while (base.endsWith(QLatin1Char('/'))) base.chop(1);
    if (!base.startsWith(QLatin1String("http://"), Qt::CaseInsensitive) &&
        !base.startsWith(QLatin1String("https://"), Qt::CaseInsensitive)) {
        base.prepend(QStringLiteral("http://"));
    }
    const QString path = serviceAndMethodPath.startsWith(QLatin1Char('/'))
        ? serviceAndMethodPath : (QLatin1Char('/') + serviceAndMethodPath);
    const QString fullUrl = base + path;

    CURL* curl = curl_easy_init();
    if (!curl) {
        resp.error = QStringLiteral("Failed to initialize libcurl handle.");
        return resp;
    }

    const QByteArray urlUtf8 = fullUrl.toUtf8();
    const QByteArray frame = frameGrpcMessage(protoPayload);
    QByteArray bodyOut;
    QList<QPair<QString, QString>> hdrsOut;

    curl_easy_setopt(curl, CURLOPT_URL, urlUtf8.constData());
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, frame.constData());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(frame.size()));
    const bool isTls = fullUrl.startsWith(QLatin1String("https://"), Qt::CaseInsensitive);
    curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, isTls ? CURL_HTTP_VERSION_2TLS : CURL_HTTP_VERSION_2_PRIOR_KNOWLEDGE);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, verifySsl ? 1L : 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, verifySsl ? 2L : 0L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, static_cast<long>(qMax(1.0, timeoutSec) * 1000.0));
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeBodyCb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &bodyOut);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, writeHeaderCb);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &hdrsOut);

    struct curl_slist* hlist = nullptr;
    hlist = curl_slist_append(hlist, "Content-Type: application/grpc");
    hlist = curl_slist_append(hlist, "TE: trailers");
    for (const auto& [k, v] : metadata) {
        if (k.trimmed().isEmpty()) continue;
        const QByteArray line = (k.trimmed().toLower() + QStringLiteral(": ") + v).toUtf8();
        hlist = curl_slist_append(hlist, line.constData());
    }
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, hlist);

    QElapsedTimer timer;
    timer.start();
    const CURLcode rc = curl_easy_perform(curl);
    resp.elapsedMs = static_cast<double>(timer.nsecsElapsed()) / 1e6;

    long code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    resp.httpStatus = static_cast<int>(code);
    resp.headers = hdrsOut;

    curl_slist_free_all(hlist);
    curl_easy_cleanup(curl);

    if (rc != CURLE_OK) {
        resp.error = QString::fromUtf8(curl_easy_strerror(rc));
        return resp;
    }

    for (const auto& [k, v] : hdrsOut) {
        if (k.compare(QLatin1String("grpc-status"), Qt::CaseInsensitive) == 0) resp.grpcStatus = v.toInt();
        else if (k.compare(QLatin1String("grpc-message"), Qt::CaseInsensitive) == 0) resp.grpcMessage = v;
    }

    QByteArray protoBytes;
    if (unframeGrpcMessage(bodyOut, &protoBytes)) {
        resp.rawPayload = protoBytes;
    } else {
        resp.rawPayload = bodyOut;
    }
    resp.ok = (resp.grpcStatus == 0 || (resp.grpcStatus == -1 && resp.httpStatus == 200));
    return resp;
}

QStringList reflectGrpcServices(const QString& endpointUrl, bool verifySsl, QString* errorOut) {
    // ServerReflectionRequest { string list_services = 7; } -> field 7, wire 2, value "*"
    QByteArray req;
    appendKey(req, 7, 2);
    appendVarint(req, 1);
    req.append('*');

    const GrpcResponse resp = invokeGrpcUnary(
        endpointUrl,
        QStringLiteral("/grpc.reflection.v1alpha.ServerReflection/ServerReflectionInfo"),
        req, {}, verifySsl, 8.0);
    if (!resp.error.isEmpty()) {
        if (errorOut) *errorOut = resp.error;
        return {};
    }
    if (resp.grpcStatus > 0) {
        if (errorOut) *errorOut = QStringLiteral("gRPC status %1: %2").arg(resp.grpcStatus).arg(resp.grpcMessage);
        return {};
    }
    // Extract service name strings from ListServiceResponse (field 6 -> repeated field 1 -> field 1)
    QStringList services;
    const QString decoded = QString::fromLatin1(resp.rawPayload);
    static const QRegularExpression reSvc(QStringLiteral(R"(([a-zA-Z_][a-zA-Z0-9_]*\.[a-zA-Z0-9_.]+))"));
    auto it = reSvc.globalMatch(decoded);
    while (it.hasNext()) {
        const QString s = it.next().captured(1);
        if (!services.contains(s)) services.append(s);
    }
    if (services.isEmpty() && errorOut) {
        *errorOut = QStringLiteral("No services returned (server reflection may be disabled).");
    }
    return services;
}

} // namespace core
