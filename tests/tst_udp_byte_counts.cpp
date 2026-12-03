#include <QtTest>
#include <QtWidgets>
#include "app.h"
#include "frmudpclient.h"
#include "frmudpserver.h"

class UdpByteCountsTest : public QObject
{
    Q_OBJECT

    static quint64 count(QWidget *widget, const char *name)
    {
        const QString text = widget->findChild<QLabel *>(name)->text();
        QRegExp digits("[0-9]+");
        return digits.indexIn(text) < 0 ? quint64(-1) : digits.cap().toULongLong();
    }

    static bool send(QWidget *widget, const QString &ip, int port, const QString &data)
    {
        return QMetaObject::invokeMethod(widget, "sendData", Qt::DirectConnection,
                                        Q_ARG(QString, ip), Q_ARG(int, port), Q_ARG(QString, data));
    }

private slots:
    void init()
    {
        App::Intervals = QStringList() << "1000";
        App::HexSendUdpClient = App::HexSendUdpServer = false;
        App::HexReceiveUdpClient = App::HexReceiveUdpServer = false;
        App::AsciiUdpClient = App::AsciiUdpServer = false;
        App::DebugUdpClient = App::DebugUdpServer = false;
        App::AutoSendUdpClient = App::AutoSendUdpServer = false;
        App::IntervalUdpClient = 1000;
        App::BatchCountUdpClient = 1;
        App::SelectAllUdpServer = false;
    }

    void clientConfigurationRoundTrip()
    {
        QTemporaryDir settings;
        App::ConfigFile = settings.filePath("test.ini");
        frmUdpClient client;
        QComboBox *data = client.findChild<QComboBox *>("cboxData");
        QComboBox *local = client.findChild<QComboBox *>("cboxLocalIP");
        QSpinBox *port = client.findChild<QSpinBox *>("spinLocalPort");
        QLineEdit *remote = client.findChild<QLineEdit *>("txtServerIP");
        QLineEdit *remotePort = client.findChild<QLineEdit *>("txtServerPort");
        QCheckBox *hex = client.findChild<QCheckBox *>("ckHexSend");
        QCheckBox *ascii = client.findChild<QCheckBox *>("ckAscii");
        const QString payload = QString::fromUtf8("报文 \\\"\r\n00 FF");
        data->setEditText(payload);
        local->setCurrentIndex(local->findData("127.0.0.1"));
        port->setValue(65535);
        remote->setText("239.255.0.1");
        remotePort->setText("12345");
        hex->setChecked(true);
        ascii->setChecked(true);
        QString error;
        const QString path = settings.filePath(QString::fromUtf8("配置.json"));
        QVERIFY2(client.saveConfiguration(path, error), qPrintable(error));
        QFile saved(path);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        const QJsonObject config = QJsonDocument::fromJson(saved.readAll()).object();
        saved.close();
        QCOMPARE(config.value("data").toString(), payload);
        QCOMPARE(config.value("localPort").toInt(), 65535);

        data->setEditText("changed");
        local->setCurrentIndex(0);
        port->setValue(0);
        remote->setText("127.0.0.1");
        remotePort->setText("80");
        hex->setChecked(false);
        ascii->setChecked(false);
        QVERIFY2(client.loadConfiguration(path, error), qPrintable(error));
        QCOMPARE(data->currentText(), payload);
        QCOMPARE(local->currentData().toString(), QString("127.0.0.1"));
        QCOMPARE(port->value(), 65535);
        QCOMPARE(remote->text(), QString("239.255.0.1"));
        QCOMPARE(remotePort->text(), QString("12345"));
        QVERIFY(hex->isChecked());
        QVERIFY(ascii->isChecked());
        QCOMPARE(App::UdpServerPort, 12345);
        QCOMPARE(client.findChild<QUdpSocket *>()->state(), QAbstractSocket::UnconnectedState);
        QCOMPARE(count(&client, "labSentBytes"), quint64(0));

        // Invalid files must leave all current settings intact.
        QList<QByteArray> invalid;
        invalid << "{" << "[]" << "{}";
        const QStringList keys = QStringList() << "remotePort" << "localPort" << "version" << "hexSend";
        foreach (const QString &key, keys) {
            QJsonObject broken = config;
            broken.insert(key, key == "remotePort" ? QJsonValue(65536) :
                          key == "localPort" ? QJsonValue(1.5) : QJsonValue("invalid"));
            invalid << QJsonDocument(broken).toJson();
        }
        foreach (const QByteArray &json, invalid) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            QCOMPARE(file.write(json), qint64(json.size()));
            file.close();
            QVERIFY(!client.loadConfiguration(path, error));
            QVERIFY(!error.isEmpty());
            QCOMPARE(data->currentText(), payload);
            QCOMPARE(port->value(), 65535);
            QCOMPARE(remotePort->text(), QString("12345"));
            QCOMPARE(App::UdpServerPort, 12345);
        }
        QVERIFY(!client.loadConfiguration(settings.filePath("missing.json"), error));
        QVERIFY(!client.saveConfiguration(settings.filePath("missing/config.json"), error));

        // Automatic address/port and an empty payload also survive export/import.
        local->setCurrentIndex(0);
        port->setValue(0);
        data->setEditText("");
        QVERIFY(client.saveConfiguration(path, error));
        local->setCurrentIndex(local->findData("127.0.0.1"));
        port->setValue(1234);
        data->setEditText("changed");
        QVERIFY(client.loadConfiguration(path, error));
        QCOMPARE(local->currentIndex(), 0);
        QCOMPARE(port->value(), 0);
        QVERIFY(data->currentText().isEmpty());
    }

    void clientTimedBatch_data()
    {
        QTest::addColumn<int>("batchSize");
        QTest::newRow("default") << 1;
        QTest::newRow("ten") << 10;
        QTest::newRow("twenty") << 20;
    }

    void clientTimedBatch()
    {
        QFETCH(int, batchSize);
        QTemporaryDir settings;
        App::ConfigFile = settings.filePath("test.ini");
        App::Intervals.prepend("1");
        App::IntervalUdpClient = 1;
        QUdpSocket peer;
        QVERIFY(peer.bind(QHostAddress(QHostAddress::LocalHost), 0));

        frmUdpClient client;
        QComboBox *local = client.findChild<QComboBox *>("cboxLocalIP");
        local->setCurrentIndex(local->findData("127.0.0.1"));
        client.findChild<QLineEdit *>("txtServerIP")->setText("127.0.0.1");
        client.findChild<QLineEdit *>("txtServerPort")->setText(QString::number(peer.localPort()));
        client.findChild<QComboBox *>("cboxData")->setEditText("01 02 FF");
        client.findChild<QCheckBox *>("ckHexSend")->setChecked(true);
        client.findChild<QCheckBox *>("ckShow")->setChecked(true);
        QSpinBox *batch = client.findChild<QSpinBox *>("spinBatchCount");
        QCOMPARE(batch->value(), 1);
        batch->setValue(batchSize);

        QTimer *sendTimer = client.findChild<QTimer *>("sendTimer");
        QCOMPARE(sendTimer->interval(), 1);
        sendTimer->setSingleShot(true);
        QSignalSpy triggered(sendTimer, &QTimer::timeout);
        QCheckBox *autoSend = client.findChild<QCheckBox *>("ckAutoSend");
        autoSend->setChecked(true);
        QTRY_COMPARE(triggered.size(), 1);
        autoSend->setChecked(false);

        const QByteArray payload = QByteArray::fromHex("0102ff");
        for (int i = 0; i < batchSize; ++i) {
            QTRY_VERIFY(peer.hasPendingDatagrams());
            QCOMPARE(peer.receiveDatagram().data(), payload);
        }
        QVERIFY(!peer.hasPendingDatagrams());
        QCOMPARE(count(&client, "labSentBytes"), quint64(batchSize * payload.size()));

        client.findChild<QPushButton *>("btnSend")->click();
        QTRY_VERIFY(peer.hasPendingDatagrams());
        QCOMPARE(peer.receiveDatagram().data(), payload);
        QVERIFY(!peer.hasPendingDatagrams());
        QCOMPARE(count(&client, "labSentBytes"), quint64((batchSize + 1) * payload.size()));
        QSettings saved(App::ConfigFile, QSettings::IniFormat);
        QCOMPARE(saved.value("UdpClientConfig/BatchCountUdpClient").toInt(), batchSize);
    }

    void counters_data()
    {
        QTest::addColumn<bool>("server");
        QTest::newRow("UDP client") << false;
        QTest::newRow("UDP server") << true;
    }

    void counters()
    {
        QFETCH(bool, server);
        QTemporaryDir settings;
        App::ConfigFile = settings.filePath("test.ini");
        QScopedPointer<QWidget> widget(server ? static_cast<QWidget *>(new frmUdpServer)
                                              : static_cast<QWidget *>(new frmUdpClient));
        QUdpSocket *socket = widget->findChild<QUdpSocket *>();
        QVERIFY(socket->bind(QHostAddress(QHostAddress::LocalHost), 0));
        QUdpSocket peer;
        QVERIFY(peer.bind(QHostAddress(QHostAddress::LocalHost), 0));
        QCOMPARE(count(widget.data(), "labReceivedBytes"), quint64(0));
        QCOMPARE(count(widget.data(), "labSentBytes"), quint64(0));

        // Hex text contains eight characters, but only three bytes are sent.
        widget->findChild<QCheckBox *>("ckHexSend")->setChecked(true);
        QVERIFY(send(widget.data(), "127.0.0.1", peer.localPort(), "00 01 FF"));
        QTRY_VERIFY(peer.hasPendingDatagrams());
        QByteArray payload(3, '\0');
        QCOMPARE(peer.readDatagram(payload.data(), payload.size()), qint64(3));
        QCOMPARE(payload, QByteArray::fromHex("0001ff"));
        QCOMPARE(count(widget.data(), "labSentBytes"), quint64(3));

        // Failed writes must not increase the total.
        QVERIFY(send(widget.data(), "invalid-address", peer.localPort(), "00 01 FF"));
        QCOMPARE(count(widget.data(), "labSentBytes"), quint64(3));

        const QString previousLog = widget->findChild<QTextEdit *>("txtMain")->toPlainText();
        widget->findChild<QCheckBox *>("ckShow")->setChecked(true);
        widget->findChild<QCheckBox *>("ckHexReceive")->setChecked(true);
        QCOMPARE(peer.writeDatagram(payload, QHostAddress::LocalHost, socket->localPort()), qint64(3));
        QTRY_COMPARE(count(widget.data(), "labReceivedBytes"), quint64(3));
        QCOMPARE(peer.writeDatagram(QByteArray("ab\r\n"), QHostAddress::LocalHost, socket->localPort()), qint64(4));
        QTRY_COMPARE(count(widget.data(), "labReceivedBytes"), quint64(7));
        QCOMPARE(widget->findChild<QTextEdit *>("txtMain")->toPlainText(), previousLog);
        if (server) {
            QCOMPARE(count(widget.data(), "labReceivedDatagrams"), quint64(2));
            QCOMPARE(peer.writeDatagram(QByteArray(), QHostAddress::LocalHost, socket->localPort()), qint64(0));
            QTRY_COMPARE(count(widget.data(), "labReceivedDatagrams"), quint64(3));
            QCOMPARE(count(widget.data(), "labReceivedBytes"), quint64(7));
        }

        widget->findChild<QCheckBox *>("ckHexReceive")->setChecked(false);
        widget->findChild<QCheckBox *>("ckAscii")->setChecked(true);
        widget->findChild<QPushButton *>("btnClear")->click();
        QCOMPARE(count(widget.data(), "labReceivedBytes"), quint64(7));
        QCOMPARE(count(widget.data(), "labSentBytes"), quint64(3));
        widget->findChild<QPushButton *>("btnResetCounts")->click();
        QCOMPARE(count(widget.data(), "labReceivedBytes"), quint64(0));
        if (server) {
            QCOMPARE(count(widget.data(), "labReceivedDatagrams"), quint64(0));
        }
        QCOMPARE(count(widget.data(), "labSentBytes"), quint64(0));
        QCOMPARE(peer.writeDatagram(QByteArray("x"), QHostAddress::LocalHost, socket->localPort()), qint64(1));
        QTRY_COMPARE(count(widget.data(), "labReceivedBytes"), quint64(1));
    }

    void serverKeepsRecentReceiveLog()
    {
        QTemporaryDir settings;
        App::ConfigFile = settings.filePath("test.ini");
        App::UdpListenIP = "127.0.0.1";
        App::UdpListenPort = 0;
        frmUdpServer server;
        server.findChild<QPushButton *>("btnListen")->click();
        QUdpSocket *listener = server.findChild<QUdpSocket *>();
        QVERIFY(listener->localPort() != 0);
        QUdpSocket peer;
        for (int i = 0; i < 120; ++i) {
            const QByteArray payload = "packet-" + QByteArray::number(i);
            QCOMPARE(peer.writeDatagram(payload, QHostAddress::LocalHost, listener->localPort()),
                     qint64(payload.size()));
        }

        QTRY_COMPARE(count(&server, "labReceivedDatagrams"), quint64(120));
        QTextEdit *log = server.findChild<QTextEdit *>("txtMain");
        QTRY_VERIFY(log->toPlainText().endsWith("packet-119"));
        QCOMPARE(log->document()->blockCount(), 100);
        QVERIFY(log->toPlainText().section('\n', 0, 0).endsWith("packet-20"));
    }

    void hexValidation_data()
    {
        counters_data();
    }

    void hexValidation()
    {
        QFETCH(bool, server);
        QTemporaryDir settings;
        App::ConfigFile = settings.filePath("test.ini");
        QScopedPointer<QWidget> widget(server ? static_cast<QWidget *>(new frmUdpServer)
                                              : static_cast<QWidget *>(new frmUdpClient));
        QUdpSocket peer;
        QVERIFY(peer.bind(QHostAddress(QHostAddress::LocalHost), 0));
        widget->findChild<QCheckBox *>("ckHexSend")->setChecked(true);
        widget->findChild<QCheckBox *>("ckShow")->setChecked(true);
        QLabel *hint = widget->findChild<QLabel *>("labSendHint");
        const QStringList invalid = QStringList() << "123" << "0x123" << "12GG"
                << "12 3" << "12,34" << "  \t " << "";
        foreach (const QString &input, invalid) {
            QVERIFY(send(widget.data(), "127.0.0.1", peer.localPort(), input));
            QVERIFY(!hint->isHidden());
            QVERIFY(!hint->text().isEmpty());
            QCOMPARE(count(widget.data(), "labSentBytes"), quint64(0));
        }
        QTest::qWait(30);
        QVERIFY(!peer.hasPendingDatagrams());
        QVERIFY(widget->findChild<QTextEdit *>("txtMain")->toPlainText().isEmpty());

        widget->findChild<QCheckBox *>("ckShow")->setChecked(false);
        const QStringList valid = QStringList() << "01 23" << "0123" << "01\t23\n";
        quint64 total = 0;
        foreach (const QString &input, valid) {
            QVERIFY(send(widget.data(), "127.0.0.1", peer.localPort(), input));
            QTRY_VERIFY(peer.hasPendingDatagrams());
            QByteArray received(2, '\0');
            QCOMPARE(peer.readDatagram(received.data(), received.size()), qint64(2));
            QCOMPARE(received, QByteArray::fromHex("0123"));
            total += 2;
            QCOMPARE(count(widget.data(), "labSentBytes"), total);
            QVERIFY(hint->isHidden());
            QVERIFY(widget->findChild<QTextEdit *>("txtMain")->toPlainText().endsWith("01 23"));
        }
    }

    void clientLocalAddress()
    {
        QTemporaryDir settings;
        App::ConfigFile = settings.filePath("test.ini");
        frmUdpClient client;
        QUdpSocket peer;
        QVERIFY(peer.bind(QHostAddress(QHostAddress::LocalHost), 0));
        QComboBox *local = client.findChild<QComboBox *>("cboxLocalIP");
        QLabel *endpoint = client.findChild<QLabel *>("labLocalEndpoint");
        QLabel *hint = client.findChild<QLabel *>("labSendHint");
        QCOMPARE(local->currentIndex(), 0);
        const int loopback = local->findData("127.0.0.1");
        QVERIFY(loopback > 0);
        const QList<int> choices = QList<int>() << 0 << loopback << 0;
        quint64 receivedTotal = 0;
        foreach (int choice, choices) {
            local->setCurrentIndex(choice);
            QVERIFY(send(&client, "127.0.0.1", peer.localPort(), "abc"));
            QTRY_VERIFY(peer.hasPendingDatagrams());
            QHostAddress source;
            quint16 port = 0;
            QByteArray data(3, '\0');
            QCOMPARE(peer.readDatagram(data.data(), data.size(), &source, &port), qint64(3));
            QCOMPARE(source, QHostAddress(QHostAddress::LocalHost));
            QVERIFY(port > 0);
            QVERIFY(endpoint->text().contains(QString("[127.0.0.1]:%1").arg(port)));
            QCOMPARE(peer.writeDatagram("ok", source, port), qint64(2));
            receivedTotal += 2;
            QTRY_COMPARE(count(&client, "labReceivedBytes"), receivedTotal);
        }
        QTRY_COMPARE(count(&client, "labReceivedBytes"), quint64(6));
        QCOMPARE(count(&client, "labSentBytes"), quint64(9));
        local->addItem("Unavailable test IP", "192.0.2.123");
        local->setCurrentIndex(local->count() - 1);
        QVERIFY(send(&client, "127.0.0.1", peer.localPort(), "abc"));
        QVERIFY(!hint->isHidden());
        QCOMPARE(count(&client, "labSentBytes"), quint64(9));
        QVERIFY(!peer.hasPendingDatagrams());
    }

    void clientLocalPort()
    {
        QTemporaryDir settings;
        App::ConfigFile = settings.filePath("test.ini");
        frmUdpClient client;
        QUdpSocket peer, reservation;
        QVERIFY(peer.bind(QHostAddress(QHostAddress::LocalHost), 0, QUdpSocket::DontShareAddress));
        QVERIFY(reservation.bind(QHostAddress(QHostAddress::LocalHost), 0, QUdpSocket::DontShareAddress));
        const quint16 fixedPort = reservation.localPort();
        reservation.close();
        QSpinBox *portInput = client.findChild<QSpinBox *>("spinLocalPort");
        QCOMPARE(portInput->value(), 0);
        QCOMPARE(portInput->maximum(), 65535);
        portInput->setValue(fixedPort);
        for (int i = 0; i < 2; ++i) {
            QVERIFY(send(&client, "127.0.0.1", peer.localPort(), "abc"));
            QTRY_VERIFY(peer.hasPendingDatagrams());
            QByteArray payload(3, '\0');
            QHostAddress source;
            quint16 sourcePort = 0;
            QCOMPARE(peer.readDatagram(payload.data(), payload.size(), &source, &sourcePort), qint64(3));
            QCOMPARE(sourcePort, fixedPort);
            QCOMPARE(peer.writeDatagram("ok", source, sourcePort), qint64(2));
            QTRY_COMPARE(count(&client, "labReceivedBytes"), quint64((i + 1) * 2));
        }
        portInput->setValue(peer.localPort()); // Occupied port must not silently fall back.
        QVERIFY(send(&client, "127.0.0.1", peer.localPort(), "abc"));
        QVERIFY(!client.findChild<QLabel *>("labSendHint")->isHidden());
        QCOMPARE(count(&client, "labSentBytes"), quint64(6));
        QVERIFY(!peer.hasPendingDatagrams());
        portInput->setValue(0);
        QVERIFY(send(&client, "127.0.0.1", peer.localPort(), "abc"));
        QTRY_VERIFY(peer.hasPendingDatagrams());
        QCOMPARE(count(&client, "labSentBytes"), quint64(9));
        QVERIFY(client.findChild<QLabel *>("labSendHint")->isHidden());
    }

    void multicastLoopback()
    {
        QTemporaryDir settings;
        App::ConfigFile = settings.filePath("test.ini");
        frmUdpServer server;
        QComboBox *listenIP = server.findChild<QComboBox *>("cboxListenIP");
        int selected = -1;
        for (int i = 0; i < listenIP->count(); ++i) {
            if (listenIP->itemText(i) != "127.0.0.1") { selected = i; break; }
        }
        if (selected < 0) { QSKIP("No active non-loopback IPv4 interface available"); }
        listenIP->setCurrentIndex(selected);
        const QString localIP = listenIP->currentText();
        QUdpSocket reservation;
        QVERIFY(reservation.bind(QHostAddress(QHostAddress::AnyIPv4), 0));
        const quint16 port = reservation.localPort();
        reservation.close();
        server.findChild<QLineEdit *>("txtListenPort")->setText(QString::number(port));
        server.findChild<QCheckBox *>("ckMulticast")->setChecked(true);
        server.findChild<QLineEdit *>("txtMulticastGroup")->setText("239.255.0.1");
        QPushButton *listen = server.findChild<QPushButton *>("btnListen");
        listen->click();
        QVERIFY2(!server.findChild<QLineEdit *>("txtMulticastGroup")->isEnabled(),
                 qPrintable(server.findChild<QLabel *>("labSendHint")->text()));
        frmUdpClient client;
        QComboBox *source = client.findChild<QComboBox *>("cboxLocalIP");
        const int sourceIndex = source->findData(localIP);
        QVERIFY(sourceIndex > 0);
        source->setCurrentIndex(sourceIndex);
        QVERIFY(send(&client, "239.255.0.1", port, "group-test"));
        QCOMPARE(count(&client, "labSentBytes"), quint64(10));
        QTRY_COMPARE(count(&server, "labReceivedBytes"), quint64(10));
        listen->click();
        QCOMPARE(server.findChild<QUdpSocket *>()->state(), QAbstractSocket::UnconnectedState);
        QVERIFY(server.findChild<QLineEdit *>("txtMulticastGroup")->isEnabled());
        listen->click(); // Joining again after leaving must work.
        QCOMPARE(server.findChild<QUdpSocket *>()->state(), QAbstractSocket::BoundState);
        listen->click();
    }

    void multicastRejectsInvalidGroup()
    {
        QTemporaryDir settings;
        App::ConfigFile = settings.filePath("test.ini");
        frmUdpServer server;
        server.findChild<QCheckBox *>("ckMulticast")->setChecked(true);
        QLineEdit *group = server.findChild<QLineEdit *>("txtMulticastGroup");
        const QStringList invalid = QStringList() << "127.0.0.1" << "garbage" << "ff02::1";
        foreach (const QString &address, invalid) {
            group->setText(address);
            server.findChild<QPushButton *>("btnListen")->click();
            QCOMPARE(server.findChild<QUdpSocket *>()->state(), QAbstractSocket::UnconnectedState);
            QVERIFY(!server.findChild<QLabel *>("labSendHint")->isHidden());
            QVERIFY(group->isEnabled());
        }
    }

    void serverMissingTarget()
    {
        QTemporaryDir settings;
        App::ConfigFile = settings.filePath("test.ini");
        frmUdpServer server;
        QLabel *hint = server.findChild<QLabel *>("labSendHint");
        QPushButton *button = server.findChild<QPushButton *>("btnSend");
        QListWidget *clients = server.findChild<QListWidget *>("listWidget");
        QCheckBox *all = server.findChild<QCheckBox *>("ckSelectAll");
        server.findChild<QComboBox *>("cboxData")->setEditText("abc");
        QVERIFY(hint->isHidden());
        button->click();
        QVERIFY(hint->text().contains(QString::fromUtf8("暂无客户端")));
        QVERIFY(!hint->isHidden());
        all->setChecked(true);
        button->click();
        QVERIFY(hint->text().contains(QString::fromUtf8("暂无客户端")));
        all->setChecked(false);

        QUdpSocket peer;
        QVERIFY(peer.bind(QHostAddress(QHostAddress::LocalHost), 0));
        clients->addItem(QString("127.0.0.1:%1").arg(peer.localPort()));
        clients->setCurrentRow(0);
        clients->clearSelection(); // A current row is not necessarily selected.
        button->click();
        QVERIFY(hint->text().contains(QString::fromUtf8("请选择")));
        QCOMPARE(count(&server, "labSentBytes"), quint64(0));
        QVERIFY(!peer.hasPendingDatagrams());
        // Repeated timer callbacks update one inline hint without dialogs.
        for (int i = 0; i < 3; ++i) {
            QVERIFY(QMetaObject::invokeMethod(&server, "on_btnSend_clicked"));
        }
        QCOMPARE(count(&server, "labSentBytes"), quint64(0));
        clients->item(0)->setSelected(true);
        button->click();
        QTRY_VERIFY(peer.hasPendingDatagrams());
        QCOMPARE(count(&server, "labSentBytes"), quint64(3));
        QVERIFY(hint->isHidden());
    }

    void serverGroupSend()
    {
        QTemporaryDir settings;
        App::ConfigFile = settings.filePath("test.ini");
        frmUdpServer server;
        QUdpSocket first, second;
        QVERIFY(first.bind(QHostAddress(QHostAddress::LocalHost), 0));
        QVERIFY(second.bind(QHostAddress(QHostAddress::LocalHost), 0));
        QListWidget *clients = server.findChild<QListWidget *>("listWidget");
        clients->addItem(QString("127.0.0.1:%1").arg(first.localPort()));
        clients->addItem(QString("127.0.0.1:%1").arg(second.localPort()));
        server.findChild<QCheckBox *>("ckSelectAll")->setChecked(true);
        server.findChild<QComboBox *>("cboxData")->setEditText("abc");
        server.findChild<QPushButton *>("btnSend")->click();
        QTRY_VERIFY(first.hasPendingDatagrams());
        QTRY_VERIFY(second.hasPendingDatagrams());
        QCOMPARE(count(&server, "labSentBytes"), quint64(6));
    }
};

QTEST_MAIN(UdpByteCountsTest)
#include "tst_udp_byte_counts.moc"
