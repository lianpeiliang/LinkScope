#include "frmudpserver.h"
#include "ui_frmudpserver.h"
#include "quiwidget.h"
#include <QTextCursor>
#include <QTextDocument>

namespace {
constexpr int receiveBufferBytes = 2 * 1024 * 1024;
constexpr int datagramBufferBytes = 64 * 1024;
constexpr int logLineLimit = 100;
}

frmUdpServer::frmUdpServer(QWidget *parent) : QWidget(parent), ui(new Ui::frmUdpServer)
{
    ui->setupUi(this);
    this->initForm();
    this->initIP();
    this->initConfig();
}

frmUdpServer::~frmUdpServer()
{
    delete ui;
}

void frmUdpServer::initForm()
{
    receivedBytes = 0;
    receivedDatagrams = 0;
    sentBytes = 0;
    updateByteCounts();

    ui->labSendHint->hide();
    ui->txtMain->document()->setMaximumBlockCount(logLineLimit);

    receiveLogTimer = new QTimer(this);
    receiveLogTimer->setSingleShot(true);
    receiveLogTimer->setInterval(100);
    connect(receiveLogTimer, &QTimer::timeout, this, &frmUdpServer::flushReceiveLog);

    udpSocket = new QUdpSocket(this);
    connect(udpSocket, SIGNAL(readyRead()), this, SLOT(readData()));

    timer = new QTimer(this);
    connect(timer, SIGNAL(timeout()), this, SLOT(on_btnSend_clicked()));

    ui->cboxInterval->addItems(App::Intervals);
    ui->cboxData->addItems(App::Datas);
}

void frmUdpServer::initIP()
{
    //获取本机所有IP
    QStringList ips;
    QList<QNetworkInterface> netInterfaces = QNetworkInterface::allInterfaces();
    foreach(const QNetworkInterface  &netInterface, netInterfaces) {
        //移除虚拟机和抓包工具的虚拟网卡
        QString humanReadableName = netInterface.humanReadableName().toLower();
        if(humanReadableName.startsWith("vmware network adapter") || humanReadableName.startsWith("npcap loopback adapter")) {
            continue;
        }

        //过滤当前网络接口
        bool flag = (netInterface.flags() == (QNetworkInterface::IsUp | QNetworkInterface::IsRunning | QNetworkInterface::CanBroadcast | QNetworkInterface::CanMulticast));
        if(flag) {
            QList<QNetworkAddressEntry> addrs = netInterface.addressEntries();
            foreach(QNetworkAddressEntry addr, addrs) {
                //只取出IPV4的地址
                if(addr.ip().protocol() == QAbstractSocket::IPv4Protocol) {
                    QString ip4 = addr.ip().toString();
                    if(ip4 != "127.0.0.1") {
                        ips.append(ip4);
                    }
                }
            }
        }
    }

    ui->cboxListenIP->addItems(ips);
    ui->cboxListenIP->addItem("127.0.0.1");
}

void frmUdpServer::initConfig()
{
    ui->ckHexSend->setChecked(App::HexSendUdpServer);
    connect(ui->ckHexSend, SIGNAL(stateChanged(int)), this, SLOT(saveConfig()));

    ui->ckHexReceive->setChecked(App::HexReceiveUdpServer);
    connect(ui->ckHexReceive, SIGNAL(stateChanged(int)), this, SLOT(saveConfig()));

    ui->ckAscii->setChecked(App::AsciiUdpServer);
    connect(ui->ckAscii, SIGNAL(stateChanged(int)), this, SLOT(saveConfig()));

    ui->ckDebug->setChecked(App::DebugUdpServer);
    connect(ui->ckDebug, SIGNAL(stateChanged(int)), this, SLOT(saveConfig()));

    ui->ckAutoSend->setChecked(App::AutoSendUdpServer);
    connect(ui->ckAutoSend, SIGNAL(stateChanged(int)), this, SLOT(saveConfig()));

    ui->cboxInterval->setCurrentIndex(ui->cboxInterval->findText(QString::number(App::IntervalUdpServer)));
    connect(ui->cboxInterval, SIGNAL(currentIndexChanged(int)), this, SLOT(saveConfig()));

    ui->cboxListenIP->setCurrentIndex(ui->cboxListenIP->findText(App::UdpListenIP));
    connect(ui->cboxListenIP, SIGNAL(currentIndexChanged(int)), this, SLOT(saveConfig()));

    ui->txtListenPort->setText(QString::number(App::UdpListenPort));
    connect(ui->txtListenPort, SIGNAL(textChanged(QString)), this, SLOT(saveConfig()));

    ui->ckSelectAll->setChecked(App::SelectAllUdpServer);
    connect(ui->ckSelectAll, SIGNAL(stateChanged(int)), this, SLOT(saveConfig()));

    this->changeTimer();
}

void frmUdpServer::saveConfig()
{
    App::HexSendUdpServer = ui->ckHexSend->isChecked();
    App::HexReceiveUdpServer = ui->ckHexReceive->isChecked();
    App::AsciiUdpServer = ui->ckAscii->isChecked();
    App::DebugUdpServer = ui->ckDebug->isChecked();
    App::AutoSendUdpServer = ui->ckAutoSend->isChecked();
    App::IntervalUdpServer = ui->cboxInterval->currentText().toInt();
    App::UdpListenIP = ui->cboxListenIP->currentText();
    App::UdpListenPort = ui->txtListenPort->text().trimmed().toInt();
    App::SelectAllUdpServer = ui->ckSelectAll->isChecked();
    App::writeConfig();

    this->changeTimer();
}

void frmUdpServer::changeTimer()
{
    timer->setInterval(App::IntervalUdpServer);
    if (App::AutoSendUdpServer) {
        if (!timer->isActive()) {
            timer->start();
        }
    } else {
        if (timer->isActive()) {
            timer->stop();
        }
    }
}

void frmUdpServer::append(int type, const QString &data, bool clear)
{
    if (clear) {
        receiveLogTimer->stop();
        pendingReceiveLog.clear();
        ui->txtMain->clear();
        return;
    }

    if (ui->ckShow->isChecked()) {
        return;
    }

    //过滤回车换行符
    QString strData = data;
    strData = strData.replace("\r", "");
    strData = strData.replace("\n", "");

    if (type == 0) {
        flushReceiveLog();
        ui->txtMain->setTextColor(QColor("darkgreen"));
        ui->txtMain->append(tr("时间[%1] 发送: %2").arg(TIMEMS, strData));
        return;
    }

    if (pendingReceiveLog.size() == logLineLimit) {
        pendingReceiveLog.removeFirst();
    }
    pendingReceiveLog.append(tr("时间[%1] 接收: %2").arg(TIMEMS, strData));
    if (!receiveLogTimer->isActive()) {
        receiveLogTimer->start();
    }
}

void frmUdpServer::flushReceiveLog()
{
    if (pendingReceiveLog.isEmpty()) {
        return;
    }
    receiveLogTimer->stop();
    if (!ui->ckShow->isChecked()) {
        QTextCursor cursor(ui->txtMain->document());
        QTextCharFormat format;
        format.setForeground(Qt::red);
        cursor.movePosition(QTextCursor::End);
        cursor.beginEditBlock();
        if (!ui->txtMain->document()->isEmpty()) {
            cursor.insertBlock();
        }
        cursor.insertText(pendingReceiveLog.join(QLatin1Char('\n')), format);
        cursor.endEditBlock();
        ui->txtMain->moveCursor(QTextCursor::End);
    }
    pendingReceiveLog.clear();
}

void frmUdpServer::readData()
{
    QHostAddress host;
    quint16 port;
    char packet[datagramBufferBytes];
    QHostAddress lastHost;
    quint16 lastPort = 0;
    QString ip;
    const bool showPackets = !ui->ckShow->isChecked();
    const bool simulate = App::DebugUdpServer;
    const quint64 previousCount = receivedDatagrams;

    while (udpSocket->hasPendingDatagrams()) {
        const qint64 bytesRead = udpSocket->readDatagram(packet, sizeof(packet), &host, &port);
        if (bytesRead < 0) {
            break;
        }
        receivedBytes += static_cast<quint64>(bytesRead);
        ++receivedDatagrams;

        if (host != lastHost || port != lastPort) {
            lastHost = host;
            lastPort = port;
            ip = host.toString().remove(QStringLiteral("::ffff:"));
            if (!ip.isEmpty()) {
                clientConnected(ip, port);
            }
        }
        if (ip.isEmpty() || (!showPackets && !simulate)) {
            continue;
        }

        const QByteArray data = QByteArray::fromRawData(packet, static_cast<int>(bytesRead));
        QString buffer;
        if (App::HexReceiveUdpServer) {
            buffer = QUIHelper::byteArrayToHexStr(data);
        } else if (App::AsciiUdpServer) {
            buffer = QUIHelper::byteArrayToAsciiStr(data);
        } else {
            buffer = QString(data);
        }

        if (showPackets) {
            append(1, QString("[%1:%2] %3").arg(ip).arg(port).arg(buffer));
        }
        if (simulate) {
            int count = App::Keys.count();
            for (int i = 0; i < count; i++) {
                if (App::Keys.at(i) == buffer) {
                    sendData(ip, port, App::Values.at(i));
                    break;
                }
            }
        }
    }
    if (receivedDatagrams != previousCount) {
        updateByteCounts();
    }
}

void frmUdpServer::sendData(const QString &ip, int port, const QString &data)
{
    QByteArray buffer;
    if (App::HexSendUdpServer) {
        QString error;
        if (!QUIHelper::parseHexData(data, buffer, error)) {
            ui->labSendHint->setText(error);
            ui->labSendHint->show();
            return;
        }
    } else if (App::AsciiUdpServer) {
        buffer = QUIHelper::asciiStrToByteArray(data);
    } else {
        buffer = data.toLatin1();
    }

    ui->labSendHint->hide();
    const qint64 bytesWritten = udpSocket->writeDatagram(buffer, QHostAddress(ip), port);
    if (bytesWritten < 0) {
        return;
    }
    sentBytes += static_cast<quint64>(bytesWritten);
    updateByteCounts();

    const QString sentData = App::HexSendUdpServer
            ? QUIHelper::byteArrayToHexStr(buffer) : data;
    QString str = QString("[%1:%2] %3").arg(ip).arg(port).arg(sentData);
    append(0, str);
}

void frmUdpServer::clientConnected(const QString &ip, int port)
{
    //先过滤重复的
    QString str = QString("%1:%2").arg(ip).arg(port);
    for (int i = 0; i < ui->listWidget->count(); i++) {
        QString s = ui->listWidget->item(i)->text();
        if (str == s) {
            return;
        }
    }

    ui->listWidget->addItem(str);
    ui->labCount->setText(QString("共 %1 个客户端").arg(ui->listWidget->count()));
}

void frmUdpServer::on_btnListen_clicked()
{
    if (ui->btnListen->text() == "监听") {
        const bool multicast = ui->ckMulticast->isChecked();
        const QHostAddress group(ui->txtMulticastGroup->text().trimmed());
        QNetworkInterface iface;
        if (multicast) {
            if (group.protocol() != QAbstractSocket::IPv4Protocol || !group.isMulticast()) {
                ui->labSendHint->setText(tr("请输入有效的 IPv4 组播地址（224.0.0.0–239.255.255.255）。"));
                ui->labSendHint->show();
                return;
            }
            foreach (const QNetworkInterface &candidate, QNetworkInterface::allInterfaces()) {
                foreach (const QNetworkAddressEntry &entry, candidate.addressEntries()) {
                    if (entry.ip() == QHostAddress(App::UdpListenIP)) {
                        iface = candidate;
                    }
                }
            }
            if (!iface.isValid()) {
                ui->labSendHint->setText(tr("找不到监听地址对应的网卡，请重新选择监听地址。"));
                ui->labSendHint->show();
                return;
            }
        }
        bool ok = multicast
                ? udpSocket->bind(QHostAddress::AnyIPv4, App::UdpListenPort,
                                  QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint)
                : udpSocket->bind(QHostAddress(App::UdpListenIP), App::UdpListenPort);
        if (ok) {
            // Give the kernel room to queue a burst while the GUI thread is busy.
            udpSocket->setSocketOption(QAbstractSocket::ReceiveBufferSizeSocketOption, receiveBufferBytes);
        }
        if (ok && multicast) {
            ok = udpSocket->joinMulticastGroup(group, iface);
            if (ok) {
                multicastGroup = group;
                multicastInterface = iface;
            }
        }
        if (ok) {
            ui->labSendHint->hide();
            ui->ckMulticast->setEnabled(false);
            ui->txtMulticastGroup->setEnabled(false);
            ui->cboxListenIP->setEnabled(false);
            ui->txtListenPort->setEnabled(false);
            ui->btnListen->setText("关闭");
            append(0, multicast ? tr("已加入组播 %1，网卡 %2").arg(group.toString()).arg(App::UdpListenIP) : tr("监听成功"));
        } else {
            const QString error = udpSocket->errorString();
            udpSocket->abort();
            ui->labSendHint->setText(tr("监听或加入组播失败：%1").arg(error));
            ui->labSendHint->show();
        }
    } else {
        if (!multicastGroup.isNull()) {
            udpSocket->leaveMulticastGroup(multicastGroup, multicastInterface);
            multicastGroup.clear();
        }
        udpSocket->abort();
        ui->ckMulticast->setEnabled(true);
        ui->txtMulticastGroup->setEnabled(true);
        ui->cboxListenIP->setEnabled(true);
        ui->txtListenPort->setEnabled(true);
        ui->btnListen->setText("监听");
    }
}

void frmUdpServer::updateByteCounts()
{
    ui->labReceivedBytes->setText(tr("接收：%1 字节").arg(receivedBytes));
    ui->labReceivedDatagrams->setText(tr("接收报文：%1 条").arg(receivedDatagrams));
    ui->labSentBytes->setText(tr("发送：%1 字节").arg(sentBytes));
}

void frmUdpServer::on_btnResetCounts_clicked()
{
    receivedBytes = 0;
    receivedDatagrams = 0;
    sentBytes = 0;
    updateByteCounts();
}

void frmUdpServer::on_btnSave_clicked()
{
    flushReceiveLog();
    QString data = ui->txtMain->toPlainText();
    if (data.length() <= 0) {
        return;
    }

    QString fileName = QString("%1/%2.txt").arg(QUIHelper::appPath()).arg(STRDATETIME);
    QFile file(fileName);
    if (file.open(QFile::WriteOnly | QFile::Text)) {
        file.write(data.toUtf8());
        file.close();
    }

    on_btnClear_clicked();
}

void frmUdpServer::on_btnClear_clicked()
{
    append(0, "", true);
}

void frmUdpServer::on_btnSend_clicked()
{
    QString hint;
    if (ui->listWidget->count() == 0) {
        hint = tr("暂无客户端，请先启动监听，并让 UDP 客户端向本机发送一条数据。");
    } else if (!ui->ckSelectAll->isChecked() && ui->listWidget->selectedItems().isEmpty()) {
        hint = tr("请选择右侧的客户端，或勾选“对所有客户端发送”。");
    }

    QString data = ui->cboxData->currentText();
    if (hint.isEmpty() && data.isEmpty()) {
        hint = tr("请输入要发送的数据。");
    }
    ui->labSendHint->setText(hint);
    ui->labSendHint->setVisible(!hint.isEmpty());
    if (!hint.isEmpty()) {
        return;
    }

    if (ui->ckSelectAll->isChecked()) {
        for (int i = 0; i < ui->listWidget->count(); i++) {
            QString str = ui->listWidget->item(i)->text();
            QStringList list = str.split(":");
            sendData(list.at(0), list.at(1).toInt(), data);
        }
    } else {
        int row = ui->listWidget->row(ui->listWidget->selectedItems().first());
        if (row >= 0) {
            QString str = ui->listWidget->item(row)->text();
            QStringList list = str.split(":");
            sendData(list.at(0), list.at(1).toInt(), data);
        }
    }
}
