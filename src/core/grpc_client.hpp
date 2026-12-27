#pragma once

#include "core/models.hpp"

#include <QByteArray>
#include <QList>
#include <QMap>
#include <QPair>
#include <QString>
#include <QStringList>

namespace core {

struct ProtoField {
    int number = 0;
    QString name;
    QString type;     // double|float|int32|int64|uint32|uint64|sint32|sint64|bool|string|bytes|fixed32|fixed64|MessageName
    bool repeated = false;
};

struct ProtoMessage {
    QString name;
    QList<ProtoField> fields;
};

struct ProtoRpc {
    QString service;
    QString name;
    QString inputType;
    QString outputType;
    bool clientStreaming = false;
    bool serverStreaming = false;
    QString fullPath() const { return QStringLiteral("/%1/%2").arg(service, name); }
};

struct ProtoSchema {
    QString package;
    QMap<QString, ProtoMessage> messages;
    QList<ProtoRpc> rpcs;
    QStringList parseErrors;

    bool ok() const { return parseErrors.isEmpty(); }
    QString sampleJsonFor(const QString& messageName, int depth = 0) const;
};

struct GrpcResponse {
    bool ok = false;
    int httpStatus = 0;
    int grpcStatus = -1;
    QString grpcMessage;
    QByteArray rawPayload;
    QString decodedJson;
    double elapsedMs = 0.0;
    QString error;
    QList<QPair<QString, QString>> headers;
};

ProtoSchema parseProtoText(const QString& protoText);

// Protobuf binary wire codec driven by ProtoSchema
QByteArray encodeJsonToProtobuf(const ProtoSchema& schema, const QString& messageName,
                                const QString& jsonText, QString* errorOut = nullptr);
QString decodeProtobufToJson(const ProtoSchema& schema, const QString& messageName,
                             const QByteArray& wireBytes, QString* errorOut = nullptr);

// gRPC 5-byte length-prefixed framing
QByteArray frameGrpcMessage(const QByteArray& protoBytes);
bool unframeGrpcMessage(const QByteArray& frame, QByteArray* protoOut, bool* compressedOut = nullptr);

// Performs a unary gRPC call over HTTP/2 via libcurl (h2c prior knowledge for http://, h2 TLS for https://)
GrpcResponse invokeGrpcUnary(
    const QString& endpointUrl,
    const QString& serviceAndMethodPath,
    const QByteArray& protoPayload,
    const QList<QPair<QString, QString>>& metadata = {},
    bool verifySsl = true,
    double timeoutSec = 15.0);

// Queries grpc.reflection.v1alpha.ServerReflection/ServerReflectionInfo to list services (if enabled on server)
QStringList reflectGrpcServices(const QString& endpointUrl, bool verifySsl = true, QString* errorOut = nullptr);

} // namespace core
