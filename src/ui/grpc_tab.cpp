#include "ui/grpc_tab.hpp"
#include "ui/dialogs.hpp"
#include "ui/theme.hpp"
#include "ui/toast.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QStyle>
#include <QTableWidget>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

namespace ui {

GrpcTab::GrpcTab(QWidget* parent, bool dark)
    : QWidget(parent), m_dark(dark) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(8, 8, 8, 8);
    root->setSpacing(6);

    auto* topRow = new QHBoxLayout();
    m_txtUrl = new QLineEdit(QStringLiteral("http://127.0.0.1:50051"), this);
    m_txtUrl->setPlaceholderText(QStringLiteral("http://host:port (h2c) or https://host:port (TLS)"));
    m_chkVerifySsl = new QCheckBox(QStringLiteral("Verify TLS"), this);
    m_chkVerifySsl->setChecked(true);
    auto* btnReflect = new QPushButton(QStringLiteral("Reflect"), this);
    btnReflect->setToolTip(QStringLiteral("Query gRPC server reflection for available services"));
    connect(btnReflect, &QPushButton::clicked, this, &GrpcTab::reflectServices);
    m_btnInvoke = new QPushButton(QStringLiteral("Invoke"), this);
    m_btnInvoke->setObjectName(QStringLiteral("primary"));
    connect(m_btnInvoke, &QPushButton::clicked, this, &GrpcTab::invokeRpc);

    topRow->addWidget(new QLabel(QStringLiteral("Endpoint:"), this));
    topRow->addWidget(m_txtUrl, 2);
    topRow->addWidget(m_chkVerifySsl);
    topRow->addWidget(btnReflect);
    topRow->addWidget(m_btnInvoke);
    root->addLayout(topRow);

    auto* rpcRow = new QHBoxLayout();
    m_cmbRpc = new QComboBox(this);
    m_cmbRpc->setEditable(true);
    connect(m_cmbRpc, &QComboBox::currentIndexChanged, this, &GrpcTab::onRpcChanged);
    auto* btnLoadProto = new QPushButton(QStringLiteral("Load .proto…"), this);
    connect(btnLoadProto, &QPushButton::clicked, this, &GrpcTab::loadProtoFile);
    auto* btnParse = new QPushButton(QStringLiteral("Parse .proto"), this);
    connect(btnParse, &QPushButton::clicked, this, &GrpcTab::parseProto);
    rpcRow->addWidget(new QLabel(QStringLiteral("Method:"), this));
    rpcRow->addWidget(m_cmbRpc, 1);
    rpcRow->addWidget(btnLoadProto);
    rpcRow->addWidget(btnParse);
    root->addLayout(rpcRow);

    auto* split = new QSplitter(Qt::Vertical, this);

    auto* reqTabs = new QTabWidget(split);
    m_txtReqJson = new QPlainTextEdit(reqTabs);
    m_txtReqJson->setFont(theme::monoFont(10));
    reqTabs->addTab(m_txtReqJson, QStringLiteral("Message (JSON)"));

    m_txtProto = new QPlainTextEdit(reqTabs);
    m_txtProto->setFont(theme::monoFont(9));
    m_txtProto->setPlainText(QStringLiteral(
        "syntax = \"proto3\";\n"
        "package helloworld;\n\n"
        "service Greeter {\n"
        "  rpc SayHello (HelloRequest) returns (HelloReply);\n"
        "}\n\n"
        "message HelloRequest {\n"
        "  string name = 1;\n"
        "}\n\n"
        "message HelloReply {\n"
        "  string message = 1;\n"
        "}\n"));
    reqTabs->addTab(m_txtProto, QStringLiteral(".proto Definition"));

    auto* metaW = new QWidget(reqTabs);
    auto* ml = new QVBoxLayout(metaW);
    m_tblMeta = new QTableWidget(3, 2, metaW);
    m_tblMeta->setHorizontalHeaderLabels({QStringLiteral("Metadata Key"), QStringLiteral("Value")});
    m_tblMeta->verticalHeader()->setVisible(false);
    m_tblMeta->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    ml->addWidget(m_tblMeta);
    reqTabs->addTab(metaW, QStringLiteral("Metadata"));

    auto* respW = new QWidget(split);
    auto* rl = new QVBoxLayout(respW);
    rl->setContentsMargins(0, 4, 0, 0);
    auto* rHdr = new QHBoxLayout();
    m_lblStatus = new QLabel(QStringLiteral("Ready"), respW);
    m_lblStatus->setProperty("tone", QStringLiteral("dim"));
    m_lblRespMeta = new QLabel(respW);
    m_lblRespMeta->setProperty("tone", QStringLiteral("dim"));
    rHdr->addWidget(m_lblStatus);
    rHdr->addSpacing(10);
    rHdr->addWidget(m_lblRespMeta, 1);
    rl->addLayout(rHdr);

    m_txtRespJson = new QPlainTextEdit(respW);
    m_txtRespJson->setReadOnly(true);
    m_txtRespJson->setFont(theme::monoFont(10));
    rl->addWidget(m_txtRespJson, 1);

    split->setSizes({300, 300});
    root->addWidget(split, 1);

    parseProto();
}

void GrpcTab::setDark(bool dark) {
    m_dark = dark;
}

void GrpcTab::loadProtoFile() {
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Open .proto File"), {},
                                                      QStringLiteral("Protobuf (*.proto);;All files (*)"));
    if (path.isEmpty()) return;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        dialogs::warning(this, QStringLiteral("gRPC"), f.errorString());
        return;
    }
    m_txtProto->setPlainText(QString::fromUtf8(f.readAll()));
    parseProto();
}

void GrpcTab::parseProto() {
    m_schema = core::parseProtoText(m_txtProto->toPlainText());
    m_cmbRpc->clear();
    if (!m_schema.ok()) {
        Toast::warning(this, m_schema.parseErrors.join(QStringLiteral("; ")));
        return;
    }
    for (int i = 0; i < m_schema.rpcs.size(); ++i) {
        m_cmbRpc->addItem(m_schema.rpcs[i].fullPath(), i);
    }
    if (!m_schema.rpcs.isEmpty()) onRpcChanged(0);
    Toast::success(this, QStringLiteral("Parsed %1 message(s), %2 RPC(s).")
        .arg(m_schema.messages.size()).arg(m_schema.rpcs.size()));
}

void GrpcTab::onRpcChanged(int idx) {
    if (idx < 0 || idx >= m_schema.rpcs.size()) return;
    const auto& rpc = m_schema.rpcs[idx];
    m_txtReqJson->setPlainText(m_schema.sampleJsonFor(rpc.inputType));
    emit titleChanged(this, QStringLiteral("gRPC  ") + rpc.name);
}

void GrpcTab::reflectServices() {
    const QString url = m_txtUrl->text().trimmed();
    const bool ssl = m_chkVerifySsl->isChecked();
    Toast::info(this, QStringLiteral("Querying gRPC reflection…"));
    auto* fw = new QFutureWatcher<QPair<QStringList, QString>>(this);
    connect(fw, &QFutureWatcher<QPair<QStringList, QString>>::finished, this, [this, fw]() {
        const auto [svcs, err] = fw->result();
        fw->deleteLater();
        if (!err.isEmpty() || svcs.isEmpty()) {
            Toast::warning(this, err.isEmpty() ? QStringLiteral("No services found.") : err);
            return;
        }
        m_txtRespJson->setPlainText(QStringLiteral("Reflected services:\n- ") + svcs.join(QStringLiteral("\n- ")));
        Toast::success(this, QStringLiteral("Discovered %1 service(s).").arg(svcs.size()));
    });
    fw->setFuture(QtConcurrent::run([url, ssl]() {
        QString err;
        const auto svcs = core::reflectGrpcServices(url, ssl, &err);
        return qMakePair(svcs, err);
    }));
}

void GrpcTab::invokeRpc() {
    const QString url = m_txtUrl->text().trimmed();
    const QString methodPath = m_cmbRpc->currentText().trimmed();
    if (url.isEmpty() || methodPath.isEmpty()) {
        Toast::warning(this, QStringLiteral("Enter an endpoint and RPC method path."));
        return;
    }
    const int idx = m_cmbRpc->currentIndex();
    QString inType, outType;
    if (idx >= 0 && idx < m_schema.rpcs.size() && m_schema.rpcs[idx].fullPath() == methodPath) {
        inType = m_schema.rpcs[idx].inputType;
        outType = m_schema.rpcs[idx].outputType;
    }

    QString encErr;
    const QByteArray payload = inType.isEmpty()
        ? m_txtReqJson->toPlainText().toUtf8()
        : core::encodeJsonToProtobuf(m_schema, inType, m_txtReqJson->toPlainText(), &encErr);
    if (!encErr.isEmpty()) {
        dialogs::warning(this, QStringLiteral("Protobuf Encode Error"), encErr);
        return;
    }

    QList<QPair<QString, QString>> meta;
    for (int r = 0; r < m_tblMeta->rowCount(); ++r) {
        const QString k = m_tblMeta->item(r, 0) ? m_tblMeta->item(r, 0)->text().trimmed() : QString();
        const QString v = m_tblMeta->item(r, 1) ? m_tblMeta->item(r, 1)->text() : QString();
        if (!k.isEmpty()) meta.append({k, v});
    }

    m_btnInvoke->setEnabled(false);
    m_lblStatus->setText(QStringLiteral("Invoking…"));
    const bool ssl = m_chkVerifySsl->isChecked();
    const core::ProtoSchema schemaCopy = m_schema;

    auto* fw = new QFutureWatcher<core::GrpcResponse>(this);
    connect(fw, &QFutureWatcher<core::GrpcResponse>::finished, this, [this, fw, schemaCopy, outType]() {
        auto resp = fw->result();
        fw->deleteLater();
        m_btnInvoke->setEnabled(true);
        if (!resp.error.isEmpty()) {
            m_lblStatus->setText(QStringLiteral("Error"));
            m_lblStatus->setProperty("tone", QStringLiteral("error"));
            m_txtRespJson->setPlainText(resp.error);
        } else {
            const QString statusTxt = resp.grpcStatus >= 0
                ? QStringLiteral("grpc-status: %1 %2").arg(resp.grpcStatus).arg(resp.grpcMessage)
                : QStringLiteral("HTTP %1").arg(resp.httpStatus);
            m_lblStatus->setText(statusTxt);
            m_lblStatus->setProperty("tone", resp.ok ? QStringLiteral("ok") : QStringLiteral("error"));
            m_lblRespMeta->setText(QStringLiteral("%1 ms · %2 bytes").arg(resp.elapsedMs, 0, 'f', 1).arg(resp.rawPayload.size()));
            if (!outType.isEmpty() && !resp.rawPayload.isEmpty()) {
                QString decErr;
                const QString json = core::decodeProtobufToJson(schemaCopy, outType, resp.rawPayload, &decErr);
                m_txtRespJson->setPlainText(decErr.isEmpty() ? json : (decErr + QStringLiteral("\n\nHex: ") + QString::fromLatin1(resp.rawPayload.toHex(' '))));
            } else {
                m_txtRespJson->setPlainText(QString::fromLatin1(resp.rawPayload.toHex(' ')));
            }
        }
        if (auto* st = m_lblStatus->style()) { st->unpolish(m_lblStatus); st->polish(m_lblStatus); }
    });
    fw->setFuture(QtConcurrent::run([url, methodPath, payload, meta, ssl]() {
        return core::invokeGrpcUnary(url, methodPath, payload, meta, ssl);
    }));
}

} // namespace ui
