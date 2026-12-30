#include "server.h"                                                     // 引入對應的伺服器標頭檔

#include <QAbstractSocket>                                              // 引入 Socket 連線狀態與 IPv4 列舉
#include <QApplication>                                                 // 引入 Qt GUI 應用程式核心（main() 使用）
#include <QDataStream>                                                  // 引入二進位序列化串流
#include <QDateTime>                                                    // 引入日期時間與毫秒時間戳記
#include <QDesktopServices>                                             // 引入呼叫系統檔案總管開啟資料夾功能
#include <QDir>                                                         // 引入資料夾路徑與建立目錄操作
#include <QHBoxLayout>                                                  // 引入水平排版器
#include <QHostAddress>                                                 // 引入 IP 位址類別
#include <QIODevice>                                                    // 引入讀寫開啟模式旗標
#include <QLabel>                                                       // 引入文字標籤元件
#include <QListWidget>                                                  // 引入列表框元件
#include <QNetworkInterface>                                            // 引入網卡查詢（自動列出本機區網 IP）
#include <QPlainTextEdit>                                               // 引入多行純文字編輯區（高效顯示日誌）
#include <QPushButton>                                                  // 引入按鈕元件
#include <QTcpServer>                                                   // 引入 TCP 伺服器實作
#include <QTcpSocket>                                                   // 引入 TCP 連線實作
#include <QTimer>                                                       // 引入計時器
#include <QUrl>                                                         // 引入檔案 URI 轉換
#include <QVBoxLayout>                                                  // 引入垂直排版器
#include <utility>                                                      // 引入 std::as_const（避免 Qt 容器 range-for 觸發深拷貝）

namespace {                                                             // 匿名命名空間：常數僅限本檔案內部使用
constexpr quint64 kMaxUploadBytes = 100ull * 1024ull * 1024ull;         // 單檔上傳大小上限 100 MB
constexpr quint32 kDemoFastSec = 10;                                    // 展示用快轉模式下每一階段固定 10 秒
}                                                                       // 結束匿名命名空間

ServerCore::ServerCore(QObject *parent)                                 // ServerCore 建構函式
    : QObject(parent)                                                   // 初始化基底類別
    , m_server(new QTcpServer(this))                                    // 建立 QTcpServer（父物件設為 this 自動釋放）
    , m_pomodoroTimer(new QTimer(this))                                 // 建立番茄鐘計時器
{
    m_storageDir = QDir::current().filePath(QStringLiteral("server_storage")); // 設定伺服器暫存目錄在執行路徑下
    QDir().mkpath(m_storageDir);                                        // 若目錄不存在則自動建立（含父目錄）

    connect(m_server, &QTcpServer::newConnection,                       // 有人連進來時呼叫 onNewConnection()
            this, &ServerCore::onNewConnection);

    m_pomodoroTimer->setInterval(1000);                                 // 設定計時器間隔為 1000 毫秒（1 秒）
    connect(m_pomodoroTimer, &QTimer::timeout,                          // 每秒觸發 onPomodoroTick()
            this, &ServerCore::onPomodoroTick);
    m_pomodoroTimer->start();                                           // 啟動計時器（內部會依 m_pomodoro.running 決定是否倒數）
}

ServerCore::~ServerCore()                                               // ServerCore 解構函式
{
    stop();                                                             // 確保釋放前先關閉所有連線與檔案控制代碼
}

bool ServerCore::start(quint16 port)                                    // 啟動伺服器監聽
{
    if (m_server->isListening())                                        // 如果已在監聽中則不重複啟動
        return true;

    if (!m_server->listen(QHostAddress::AnyIPv4, port)) {               // 監聽本機所有 IPv4 網卡（含 127.0.0.1 與區網 IP）
        emitLog(QStringLiteral("啟動監聽失敗（Port %1）：%2")            // 記錄失敗原因（例如 Port 已被其他程式佔用）
                    .arg(port)
                    .arg(m_server->errorString()));
        return false;
    }

    emitLog(QStringLiteral("伺服器已啟動，監聽 Port %1，暫存目錄：%2")    // 記錄成功啟動訊息與暫存目錄位置
                .arg(m_server->serverPort())
                .arg(m_storageDir));
    return true;
}

void ServerCore::stop()                                                 // 停止伺服器並清理資源
{
    for (auto &upload : m_activeUploads) {                              // 逐一關閉尚未上傳完畢的檔案指標
        if (upload.file && upload.file->isOpen())
            upload.file->close();
    }
    m_activeUploads.clear();                                            // 清空進行中的上傳任務表

    const QList<QTcpSocket *> sockets = m_clients.keys();               // 先複製一份 socket 指標列表（避免邊走訪邊刪出錯）
    m_clients.clear();                                                  // 先清空狀態表，防止 disconnected 槽重複處理
    for (QTcpSocket *sock : sockets) {                                  // 逐一安全關閉每個客戶端連線
        if (sock) {
            sock->disconnect(this);                                     // 解除信號連接，避免觸發 onClientDisconnected
            sock->disconnectFromHost();                                 // 禮貌性通知對方關閉連線
            sock->close();                                              // 關閉 socket 描述元
            sock->deleteLater();                                        // 交給 Qt 事件迴圈安全刪除物件
        }
    }

    if (m_server->isListening())                                        // 若仍在監聽則關閉監聽埠
        m_server->close();
}

bool ServerCore::isListening() const                                    // 回傳是否監聽中
{
    return m_server->isListening();
}

quint16 ServerCore::serverPort() const                                  // 回傳目前監聽 Port
{
    return m_server->serverPort();
}

QStringList ServerCore::onlineUserNames() const                         // 取得已排序的線上暱稱列表
{
    QStringList names;                                                  // 建立回傳清單
    for (auto it = m_clients.constBegin(); it != m_clients.constEnd(); ++it) { // 走訪所有連線
        if (it.value().joined)                                          // 只納入已通過暱稱驗證的成員
            names.append(it.value().info.name);
    }
    names.sort(Qt::CaseInsensitive);                                    // 不分大小寫排序，顯示更整齊
    return names;
}

void ServerCore::onNewConnection()                                      // 處理新連入的 TCP 連線
{
    while (m_server->hasPendingConnections()) {                         // 用 while 避免同時有多人連入漏接
        QTcpSocket *socket = m_server->nextPendingConnection();         // 取得新連線的 socket 指標
        ClientSession session;                                          // 初始化該連線狀態（尚未 joined）
        session.socket = socket;                                        // 關聯 socket
        m_clients.insert(socket, session);                              // 加入客戶端管理雜湊表

        connect(socket, &QTcpSocket::readyRead,                         // 該連線有新資料抵達時呼叫讀包處理
                this, &ServerCore::onClientReadyRead);
        connect(socket, &QTcpSocket::disconnected,                      // 該連線中斷時呼叫清理與重算邏輯
                this, &ServerCore::onClientDisconnected);

        emitLog(QStringLiteral("新連線接入：%1:%2")                      // 記錄對方的 IP 與暫時 Port
                    .arg(socket->peerAddress().toString())
                    .arg(socket->peerPort()));
    }
}

void ServerCore::onClientReadyRead()                                    // 讀取客戶端送來的位元組並拆包
{
    auto *socket = qobject_cast<QTcpSocket *>(sender());                // 取得發出 readyRead 信號的那個客戶端 socket
    if (!socket || !m_clients.contains(socket))                         // 防呆：確認 socket 仍有效且受管理
        return;

    m_clients[socket].recvBuffer.append(socket->readAll());             // 將本次收到的資料附加進該客戶端專屬緩衝區

    while (m_clients.contains(socket)) {                                // 持續迴圈拆包（處理一次黏了多筆封包的情況）
        Protocol::PacketType type{};                                    // 接收拆出來的封包型態
        QByteArray payload;                                             // 接收拆出來的封包內容
        const Protocol::ExtractResult res =
            Protocol::tryExtractPacket(m_clients[socket].recvBuffer, type, payload); // 呼叫協定拆包工具

        if (res == Protocol::ExtractResult::NeedMoreData)               // 剩下的資料還不夠一包（半包）
            break;                                                      // 跳出迴圈，等待下次 readyRead 再補齊

        if (res == Protocol::ExtractResult::InvalidFrame) {             // 若遇到損壞或超限封包
            emitLog(QStringLiteral("收到無效封包，已中斷連線：%1")
                        .arg(socket->peerAddress().toString()));
            socket->disconnectFromHost();                               // 主動斷線自保
            break;
        }

        handlePacket(socket, type, payload);                            // 交由封包分流器處理這筆完整封包
    }
}

void ServerCore::onClientDisconnected()                                 // 客戶端斷線時的清理與連動重算
{
    auto *socket = qobject_cast<QTcpSocket *>(sender());                // 取得斷線的 socket
    if (!socket || !m_clients.contains(socket))                         // 避免重複處理
        return;

    // 清除該連線中斷前尚未傳完的暫存檔，避免留下垃圾檔
    for (auto it = m_activeUploads.begin(); it != m_activeUploads.end();) { // 遍歷上傳中表
        if (it.value().uploaderSocket == socket) {                      // 找到屬於該斷線者的未完成上傳
            if (it.value().file && it.value().file->isOpen())
                it.value().file->close();                               // 關閉檔案控制代碼
            QFile::remove(it.value().storedPath);                       // 刪除磁碟上的不完整暫存檔
            it = m_activeUploads.erase(it);                             // 從表移除並推進迭代器
        } else {
            ++it;                                                       // 非該連線則繼續檢查下一筆
        }
    }

    const ClientSession session = m_clients.take(socket);               // 取出並從管理表移除該連線紀錄
    socket->deleteLater();                                              // 安全排程釋放 socket 物件

    if (!session.joined)                                                // 若尚未輸入暱稱加入就離線，不需廣播離開訊息
        return;

    const QString userName = session.info.name;                         // 記下離線成員暱稱
    emitLog(QStringLiteral("%1 已離開聊天室").arg(userName));            // 寫入伺服器日誌

    // 關鍵防卡死：移除離線者後立刻重算待辦事項是否已由「剩餘在線成員」全部完成
    for (Protocol::TodoItem &todo : m_todos)                            // 遍歷所有待辦
        todo.doneUsers.remove(userName);                                // 將離線者從已完成集合移出
    const quint32 autoCompletedId = removeCompletedTodos(onlineUserSet()); // 重算並移除已全員達成的項目

    // 同步移除離線者於各檔案的應讀 / 已讀集合，避免出現「已開啟 2/1」
    QList<quint32> affectedFiles;                                       // 記錄有受影響需重新廣播的 fileId
    for (auto it = m_storedFiles.begin(); it != m_storedFiles.end(); ++it) { // 遍歷全部共享檔案
        const bool removedTarget = it.value().targetUsers.remove(userName); // 從應讀集合移除
        const bool removedOpen = it.value().openedUsers.remove(userName);   // 從已讀集合移除
        if (removedTarget || removedOpen)                               // 只要有任何變動就排入通知清單
            affectedFiles.append(it.key());
    }

    broadcastUserList();                                                // 通知所有人更新線上名單
    broadcastTodoList(autoCompletedId);                                 // 通知所有人更新待辦清單（含自動結案 ID）
    for (quint32 fileId : affectedFiles)                                // 針對受影響的檔案補發已讀狀態
        broadcastFileAck(fileId);
    broadcastSystemNotice(QStringLiteral("%1 離開了聊天室").arg(userName)); // 在聊天室顯示系統離線訊息
    emit userListChanged(onlineUserNames());                            // 通知 ServerWindow 更新左側名單
}

void ServerCore::handlePacket(QTcpSocket *socket,                       // 封包總分流器
                              Protocol::PacketType type,
                              const QByteArray &payload)
{
    if (type == Protocol::PacketType::JoinReq) {                        // 尚未加入前只允許處理 JoinReq 登入封包
        handleJoinReq(socket, payload);
        return;
    }

    if (!m_clients.contains(socket) || !m_clients[socket].joined)       // 未通過 JoinReq 驗證者一律拒絕其他操作
        return;

    switch (type) {                                                     // 依封包型態呼叫對應處理函式
    case Protocol::PacketType::StatusUpdateReq:                         // 更新個人狀態
        handleStatusUpdateReq(socket, payload);
        break;
    case Protocol::PacketType::TypingReq:                               // 回報正在輸入狀態
        handleTypingReq(socket, payload);
        break;
    case Protocol::PacketType::ChatSendReq:                             // 發送聊天文字
        handleChatSendReq(socket, payload);
        break;
    case Protocol::PacketType::BookmarkToggle:                          // 切換訊息重點書籤
        handleBookmarkToggle(socket, payload);
        break;
    case Protocol::PacketType::FileUploadStartReq:                      // 申請上傳檔案
        handleFileUploadStartReq(socket, payload);
        break;
    case Protocol::PacketType::FileChunk:                               // 接收檔案分塊
        handleFileChunk(socket, payload);
        break;
    case Protocol::PacketType::FileDownloadReq:                         // 請求下載檔案分塊
        handleFileDownloadReq(socket, payload);
        break;
    case Protocol::PacketType::FileOpenAckReq:                          // 點開檔案回報已讀
        handleFileOpenAckReq(socket, payload);
        break;
    case Protocol::PacketType::FileRemindReq:                           // 提醒尚未點開檔案者
        handleFileRemindReq(socket, payload);
        break;
    case Protocol::PacketType::TodoAddReq:                              // 新增群組待辦
        handleTodoAddReq(socket, payload);
        break;
    case Protocol::PacketType::TodoToggleReq:                           // 切換待辦完成勾選
        handleTodoToggleReq(socket, payload);
        break;
    case Protocol::PacketType::PomodoroControlReq:                      // 控制同步番茄鐘
        handlePomodoroControlReq(socket, payload);
        break;
    default:                                                            // 未定義或不屬於 C->S 的封包則忽略並記錄
        emitLog(QStringLiteral("略過未處理的封包型態：0x%1")
                    .arg(static_cast<quint8>(type), 2, 16, QLatin1Char('0')));
        break;
    }
}

void ServerCore::handleJoinReq(QTcpSocket *socket, const QByteArray &payload) // 處理成員加入聊天室
{
    QDataStream in(payload);                                            // 建立唯讀反序列化串流
    Protocol::initStream(in);                                           // 套用統一協定設定
    QString rawName;                                                    // 存放對方輸入的暱稱
    in >> rawName;                                                      // 讀出暱稱
    if (in.status() != QDataStream::Ok)                                 // 檢查封包格式是否正常
        return;

    const QString name = rawName.trimmed().left(24);                    // 去除頭尾空白並限制最多 24 字元
    auto sendReject = [&](const QString &reason) {                      // 區域 Lambda：回傳拒絕加入封包
        QByteArray outPayload;
        QDataStream out(&outPayload, QIODevice::WriteOnly);
        Protocol::initStream(out);
        out << false << reason << QString();                            // accepted = false + 原因 + 空暱稱
        sendPacket(socket, Protocol::PacketType::JoinResp, outPayload);
    };

    if (name.isEmpty()) {                                               // 阻擋空白暱稱
        sendReject(QStringLiteral("暱稱不可為空白。"));
        return;
    }
    if (findSocketByName(name) != nullptr) {                            // 阻擋重複暱稱（避免待辦與已讀混淆）
        sendReject(QStringLiteral("暱稱「%1」已被使用，請換一個名稱。").arg(name));
        return;
    }

    ClientSession &session = m_clients[socket];                         // 取得該連線狀態參照並寫入資料
    session.joined = true;                                              // 標記為已正式加入
    session.info.name = name;                                           // 設定暱稱
    session.info.statusText = QStringLiteral("上線中");                  // 設定預設個人狀態文字
    session.info.isTyping = false;                                      // 初始非輸入狀態

    QByteArray okPayload;                                               // 組裝核准加入的回應封包
    QDataStream out(&okPayload, QIODevice::WriteOnly);
    Protocol::initStream(out);
    out << true << QString() << name;                                   // accepted = true + 空原因 + 核准暱稱
    sendPacket(socket, Protocol::PacketType::JoinResp, okPayload);

    emitLog(QStringLiteral("%1 加入聊天室").arg(name));                  // 記錄日誌

    // 同步既有狀態給新加入成員，確保晚加入也能看到完整現場
    broadcastUserList();                                                // 廣播最新成員名單給所有人
    {
        QByteArray pomoPayload;                                         // 單獨發送目前番茄鐘狀態給新成員
        QDataStream po(&pomoPayload, QIODevice::WriteOnly);
        Protocol::initStream(po);
        po << m_pomodoro;
        sendPacket(socket, Protocol::PacketType::PomodoroSync, pomoPayload);
    }
    broadcastTodoList(0);                                               // 重新廣播待辦清單（新成員加入後分母會變大）

    for (const Protocol::ChatMessage &msg : std::as_const(m_chatHistory)) { // 回放歷史聊天訊息給新成員
        QByteArray msgPayload;
        QDataStream mo(&msgPayload, QIODevice::WriteOnly);
        Protocol::initStream(mo);
        mo << msg;
        sendPacket(socket, Protocol::PacketType::ChatBroadcast, msgPayload);
    }

    for (auto it = m_storedFiles.constBegin(); it != m_storedFiles.constEnd(); ++it) { // 回放共享檔案清單與已讀狀態
        QByteArray metaPayload;
        QDataStream fo(&metaPayload, QIODevice::WriteOnly);
        Protocol::initStream(fo);
        fo << it.value().meta << it.value().targetUsers;                // 補發檔案中繼資訊（本體等對方按開啟再補抓）
        sendPacket(socket, Protocol::PacketType::FileMetaBroadcast, metaPayload);

        QByteArray ackPayload;
        QDataStream ao(&ackPayload, QIODevice::WriteOnly);
        Protocol::initStream(ao);
        ao << it.key() << it.value().openedUsers << it.value().targetUsers; // 補發目前哪些人已點開
        sendPacket(socket, Protocol::PacketType::FileAckSync, ackPayload);
    }

    broadcastSystemNotice(QStringLiteral("%1 加入了聊天室").arg(name));  // 廣播系統歡迎通知
    emit userListChanged(onlineUserNames());                            // 通知 ServerWindow 更新名單
}

void ServerCore::handleStatusUpdateReq(QTcpSocket *socket, const QByteArray &payload) // 更新成員自訂狀態
{
    QDataStream in(payload);
    Protocol::initStream(in);
    QString statusText;
    in >> statusText;                                                   // 讀出新狀態文字
    if (in.status() != QDataStream::Ok)
        return;

    m_clients[socket].info.statusText = statusText.trimmed().left(40);  // 去空白並限制長度最多 40 字元
    broadcastUserList();                                                // 廣播名單讓所有視窗同步顯示
}

void ServerCore::handleTypingReq(QTcpSocket *socket, const QByteArray &payload) // 更新正在輸入提示
{
    QDataStream in(payload);
    Protocol::initStream(in);
    bool isTyping = false;
    in >> isTyping;                                                     // 讀出是否正在輸入
    if (in.status() != QDataStream::Ok)
        return;

    if (m_clients[socket].info.isTyping == isTyping)                    // 狀態沒變就不重發廣播，節省流量
        return;

    m_clients[socket].info.isTyping = isTyping;                         // 更新旗標
    broadcastUserList();                                                // 廣播給所有成員顯示「某某正在輸入…」
}

void ServerCore::handleChatSendReq(QTcpSocket *socket, const QByteArray &payload) // 處理聊天訊息送出
{
    QDataStream in(payload);
    Protocol::initStream(in);
    QString content;
    in >> content;                                                      // 讀出訊息純文字
    if (in.status() != QDataStream::Ok || content.trimmed().isEmpty())  // 忽略空白訊息
        return;

    Protocol::ChatMessage msg;                                          // 組裝完整訊息物件
    msg.msgId = ++m_nextMsgId;                                          // 配發全房唯一流水號
    msg.sender = m_clients[socket].info.name;                           // 填入伺服器認證過的發送者暱稱（防偽冒）
    msg.content = content;                                              // 保留原始文字（含 **、*、==、```cpp）
    msg.timestampMs = QDateTime::currentMSecsSinceEpoch();              // 蓋上伺服器當下時間戳記
    msg.isBookmarked = false;                                           // 預設未加入重點書籤
    m_chatHistory.append(msg);                                          // 存入歷史清單供後加入者回放

    if (m_clients[socket].info.isTyping) {                              // 送出後順便清除對方的「正在輸入」狀態
        m_clients[socket].info.isTyping = false;
        broadcastUserList();
    }

    QByteArray outPayload;                                              // 序列化訊息物件並廣播給全體
    QDataStream out(&outPayload, QIODevice::WriteOnly);
    Protocol::initStream(out);
    out << msg;
    broadcastPacket(Protocol::PacketType::ChatBroadcast, outPayload);

    emitLog(QStringLiteral("[訊息 #%1] %2：%3")                         // 伺服器日誌僅顯示前 60 字並將換行換成空白
                .arg(msg.msgId)
                .arg(msg.sender, content.left(60).replace(QLatin1Char('\n'), QLatin1Char(' '))));
}

void ServerCore::handleBookmarkToggle(QTcpSocket *socket, const QByteArray &payload) // 切換重點書籤
{
    QDataStream in(payload);
    Protocol::initStream(in);
    quint32 msgId = 0;
    bool bookmarked = false;
    in >> msgId >> bookmarked;                                          // 讀出目標訊息 ID 與欲設定狀態
    if (in.status() != QDataStream::Ok)
        return;

    for (Protocol::ChatMessage &msg : m_chatHistory) {                  // 尋找對應的歷史訊息
        if (msg.msgId == msgId) {
            msg.isBookmarked = bookmarked;                              // 更新伺服器端權威狀態
            const QString byUser = m_clients[socket].info.name;         // 記錄操作者暱稱

            QByteArray outPayload;                                      // 廣播書籤更新結果給全員
            QDataStream out(&outPayload, QIODevice::WriteOnly);
            Protocol::initStream(out);
            out << msgId << bookmarked << byUser;
            broadcastPacket(Protocol::PacketType::BookmarkSync, outPayload);

            emitLog(QStringLiteral("[書籤] %1 %2訊息 #%3")
                        .arg(byUser, bookmarked ? QStringLiteral("標記") : QStringLiteral("取消"))
                        .arg(msgId));
            break;                                                      // 找到並更新完畢即跳出迴圈
        }
    }
}

void ServerCore::handleFileUploadStartReq(QTcpSocket *socket, const QByteArray &payload) // 處理上傳請求與自動版號
{
    QDataStream in(payload);
    Protocol::initStream(in);
    QString tempId;                                                     // 客戶端自產生的暫時配對 ID
    QString rawFileName;                                                // 客戶端提供的原始檔名
    quint64 fileSize = 0;                                               // 檔案位元組總數
    QString note;                                                       // 備註文字
    in >> tempId >> rawFileName >> fileSize >> note;                    // 依序讀出欄位
    if (in.status() != QDataStream::Ok)
        return;

    auto sendResp = [&](quint32 fileId, quint32 version, bool ok, const QString &reason) { // 回覆核准/拒絕上傳
        QByteArray outPayload;
        QDataStream out(&outPayload, QIODevice::WriteOnly);
        Protocol::initStream(out);
        out << tempId << fileId << version << ok << reason;
        sendPacket(socket, Protocol::PacketType::FileUploadStartResp, outPayload);
    };

    const QString cleanName = Protocol::sanitizeFileName(rawFileName);  // 移除任何路徑字元只留純檔名
    if (cleanName.isEmpty()) {                                          // 阻擋空檔名
        sendResp(0, 0, false, QStringLiteral("檔名無效。"));
        return;
    }
    if (fileSize == 0 || fileSize > kMaxUploadBytes) {                  // 阻擋 0 Byte 空檔或超過 100 MB 檔案
        sendResp(0, 0, false, QStringLiteral("檔案大小需介於 1 Byte 至 100 MB。"));
        return;
    }

    const QString versionKey = cleanName.toLower();                     // 以小寫檔名作為版號鍵（相容 Windows 不分大小寫）
    const quint32 nextId = m_nextFileId + 1;                            // 預先算出新 fileId（開檔成功才正式遞增）
    const quint32 nextVer = m_fileVersions.value(versionKey, 0) + 1;    // 同名檔案版號自動 +1（初次為 v1）
    const QString storedName =                                          // 伺服器暫存檔名加上 fileId 前綴保證絕不撞檔
        QStringLiteral("%1_%2").arg(nextId).arg(Protocol::makeVersionedFileName(cleanName, nextVer));
    const QString storedPath = QDir(m_storageDir).filePath(storedName); // 組成完整磁碟路徑

    auto file = std::make_shared<QFile>(storedPath);                    // 建立智慧指標包裝的暫存檔物件
    if (!file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {      // 嘗試建立並開啟寫入
        sendResp(0, 0, false, QStringLiteral("伺服器無法建立暫存檔。"));
        return;
    }

    m_nextFileId = nextId;                                              // 開檔成功後才正式提交遞增結果
    m_fileVersions.insert(versionKey, nextVer);                         // 更新該檔名的最新最高版號

    ActiveUpload upload;                                                // 填入上傳中任務資訊
    upload.uploaderSocket = socket;                                     // 記錄上傳者連線
    upload.meta.fileId = nextId;                                        // 檔案 ID
    upload.meta.fileName = cleanName;                                   // 邏輯原始檔名
    upload.meta.version = nextVer;                                      // 自動版號
    upload.meta.fileSize = fileSize;                                    // 檔案大小
    upload.meta.uploader = m_clients[socket].info.name;                 // 上傳者暱稱
    upload.meta.note = note.trimmed().left(80);                         // 備註限長 80 字
    upload.meta.isImage = Protocol::isImageFileName(cleanName);         // 標記是否為可繪圖圖片
    upload.meta.timestampMs = QDateTime::currentMSecsSinceEpoch();      // 記錄上傳時間
    upload.storedPath = storedPath;                                     // 儲存磁碟路徑
    upload.file = file;                                                 // 儲存檔案控制代碼
    upload.totalChunks = static_cast<quint32>(                          // 無條件進位計算總共應收幾個 64 KB 分塊
        (fileSize + Protocol::kFileChunkSize - 1) / Protocol::kFileChunkSize);

    m_activeUploads.insert(nextId, upload);                             // 登錄到上傳中表
    sendResp(nextId, nextVer, true, QString());                         // 通知客戶端可以開始送分塊了

    emitLog(QStringLiteral("[上傳開始] %1 開始傳送 %2 (v%3, %4)")
                .arg(m_clients[socket].info.name, cleanName)
                .arg(nextVer)
                .arg(Protocol::formatFileSize(fileSize)));
}

void ServerCore::handleFileChunk(QTcpSocket *socket, const QByteArray &payload) // 接收並寫入單一檔案分塊
{
    QDataStream in(payload);
    Protocol::initStream(in);
    quint32 fileId = 0;                                                 // 對應的檔案 ID
    quint32 chunkIndex = 0;                                             // 目前是第幾塊（從 0 起算）
    quint32 totalChunks = 0;                                            // 總共應有幾塊
    QByteArray data;                                                    // 本分塊的實際二進位內容
    in >> fileId >> chunkIndex >> totalChunks >> data;                  // 讀出欄位
    if (in.status() != QDataStream::Ok)
        return;

    auto it = m_activeUploads.find(fileId);                             // 確認該檔案是否處於上傳中狀態
    if (it == m_activeUploads.end())
        return;

    ActiveUpload &upload = it.value();                                  // 取得參照避免重複查詢
    if (upload.uploaderSocket != socket)                                // 安全檢查：禁止其他人亂塞別人的檔案分塊
        return;
    if (totalChunks != upload.totalChunks || chunkIndex >= totalChunks) // 檢查分塊索引合法性
        return;
    if (data.size() > static_cast<qsizetype>(Protocol::kFileChunkSize)) // 檢查單塊大小不可超過 64 KB
        return;

    const qint64 offset =                                               // 依分塊序號計算寫入磁碟的偏移位置
        static_cast<qint64>(chunkIndex) * static_cast<qint64>(Protocol::kFileChunkSize);
    if (!upload.file->seek(offset) || upload.file->write(data) != data.size()) { // 移到對應位置寫入並檢查完整寫入
        emitLog(QStringLiteral("[上傳失敗] 寫入伺服器暫存檔失敗：fileId=%1").arg(fileId));
        upload.file->close();
        QFile::remove(upload.storedPath);                               // 失敗時刪除不完整檔案
        m_activeUploads.erase(it);                                      // 清除任務
        return;
    }

    upload.receivedChunks.insert(chunkIndex);                           // 記錄這塊已成功寫入
    if (static_cast<quint32>(upload.receivedChunks.size()) < upload.totalChunks) // 若尚未收齊所有分塊
        return;                                                         // 等候下一塊繼續抵達

    upload.file->flush();                                               // 全部收齊：強制將緩衝寫入硬碟
    upload.file->close();                                               // 關閉寫入控制代碼，準備供後續讀取分發

    QSet<QString> targetUsers = onlineUserSet();                        // 以當下所有在線成員作為應確認名單
    targetUsers.remove(upload.meta.uploader);                           // 排除上傳者本人（只有其他人才需要點開已讀）

    StoredFile stored;                                                  // 轉存為已完成的共享檔案結構
    stored.meta = upload.meta;
    stored.storedPath = upload.storedPath;
    stored.targetUsers = targetUsers;

    m_activeUploads.erase(it);                                          // 從上傳中表移除
    m_storedFiles.insert(fileId, stored);                               // 加入已完成檔案表

    QByteArray metaPayload;                                             // 先廣播檔案中繼資訊給全體（含上傳者自己）
    QDataStream mo(&metaPayload, QIODevice::WriteOnly);
    Protocol::initStream(mo);
    mo << stored.meta << stored.targetUsers;
    broadcastPacket(Protocol::PacketType::FileMetaBroadcast, metaPayload);

    // 主動把檔案分塊背景分發給其他在線成員（但不代表他們已讀，須點開卡片才送 FileOpenAckReq）
    for (auto cit = m_clients.constBegin(); cit != m_clients.constEnd(); ++cit) {
        if (cit.value().joined && cit.key() != socket)                  // 排除上傳者（他本機已有原檔）
            sendStoredFileChunks(fileId, cit.key());
    }

    emitLog(QStringLiteral("[上傳完成] %1 v%2（待 %3 人點開確認）")
                .arg(stored.meta.fileName)
                .arg(stored.meta.version)
                .arg(stored.targetUsers.size()));
}

void ServerCore::handleFileDownloadReq(QTcpSocket *socket, const QByteArray &payload) // 補抓指定檔案分塊
{
    QDataStream in(payload);
    Protocol::initStream(in);
    quint32 fileId = 0;
    in >> fileId;                                                       // 讀出想下載的 fileId
    if (in.status() != QDataStream::Ok || !m_storedFiles.contains(fileId)) // 檢查檔案存在
        return;

    sendStoredFileChunks(fileId, socket);                               // 讀檔分塊回傳給該請求者
}

void ServerCore::handleFileOpenAckReq(QTcpSocket *socket, const QByteArray &payload) // 點開檔案後回報已讀
{
    QDataStream in(payload);
    Protocol::initStream(in);
    quint32 fileId = 0;
    in >> fileId;                                                       // 讀出被點開的 fileId
    if (in.status() != QDataStream::Ok)
        return;

    auto it = m_storedFiles.find(fileId);                               // 查找該共享檔案
    if (it == m_storedFiles.end())
        return;

    const QString userName = m_clients[socket].info.name;               // 取得操作者暱稱
    if (userName == it.value().meta.uploader)                           // 上傳者自己點開不列入「其他成員已讀」統計
        return;

    it.value().targetUsers.insert(userName);                            // 若為後加入成員，順便補進應讀集合確保比例正確
    it.value().openedUsers.insert(userName);                            // 登記為已實際點開確認（QSet 自動防重複）
    broadcastFileAck(fileId);                                           // 廣播最新進度給所有視窗即時刷新

    emitLog(QStringLiteral("[檔案已讀] %1 點開了 %2 v%3 (%4/%5)")
                .arg(userName, it.value().meta.fileName)
                .arg(it.value().meta.version)
                .arg(it.value().openedUsers.size())
                .arg(it.value().targetUsers.size()));
}

void ServerCore::handleFileRemindReq(QTcpSocket *socket, const QByteArray &payload) // 提醒尚未開啟檔案者
{
    QDataStream in(payload);
    Protocol::initStream(in);
    quint32 fileId = 0;
    in >> fileId;                                                       // 讀出要提醒的 fileId
    if (in.status() != QDataStream::Ok)
        return;

    auto it = m_storedFiles.constFind(fileId);
    if (it == m_storedFiles.constEnd())
        return;

    const QString fromUser = m_clients[socket].info.name;               // 發出提醒者暱稱
    QByteArray outPayload;                                              // 事先組裝好提醒通知內容
    QDataStream out(&outPayload, QIODevice::WriteOnly);
    Protocol::initStream(out);
    out << fileId << it.value().meta.fileName << it.value().meta.version << fromUser;

    int count = 0;                                                      // 記錄實際提醒人數
    for (const QString &target : std::as_const(it.value().targetUsers)) { // 只遍歷應讀對象
        if (!it.value().openedUsers.contains(target)) {                 // 只推播給還沒點開的人
            if (QTcpSocket *targetSock = findSocketByName(target)) {
                sendPacket(targetSock, Protocol::PacketType::FileRemindNotify, outPayload);
                ++count;
            }
        }
    }

    emitLog(QStringLiteral("[檔案提醒] %1 提醒 %2 位未讀成員點開 %3 v%4")
                .arg(fromUser)
                .arg(count)
                .arg(it.value().meta.fileName)
                .arg(it.value().meta.version));
}

void ServerCore::handleTodoAddReq(QTcpSocket *socket, const QByteArray &payload) // 新增群組待辦項目
{
    QDataStream in(payload);
    Protocol::initStream(in);
    QString text;
    in >> text;                                                         // 讀出待辦內容
    if (in.status() != QDataStream::Ok)
        return;

    const QString cleaned = text.trimmed().left(120);                   // 去空白並限制最多 120 字元
    if (cleaned.isEmpty())
        return;

    Protocol::TodoItem item;                                            // 建立新待辦項目
    item.id = ++m_nextTodoId;                                           // 由伺服器統一遞增給號
    item.text = cleaned;                                                // 填入內容
    item.creator = m_clients[socket].info.name;                         // 記錄建立者
    m_todos.append(item);                                               // 附加在清單尾端（符合先進先排）

    broadcastTodoList(0);                                               // 廣播最新全量待辦清單
    emitLog(QStringLiteral("[待辦新增] %1：%2").arg(item.creator, item.text));
}

void ServerCore::handleTodoToggleReq(QTcpSocket *socket, const QByteArray &payload) // 切換待辦完成狀態
{
    QDataStream in(payload);
    Protocol::initStream(in);
    quint32 todoId = 0;
    bool done = false;
    in >> todoId >> done;                                               // 讀出項目 ID 與欲設定為完成/取消完成
    if (in.status() != QDataStream::Ok)
        return;

    const QString userName = m_clients[socket].info.name;               // 取得操作者暱稱
    for (Protocol::TodoItem &item : m_todos) {                          // 尋找該筆待辦
        if (item.id == todoId) {
            if (done)
                item.doneUsers.insert(userName);                        // 按完成：加入集合
            else
                item.doneUsers.remove(userName);                        // 按取消：移出集合（防手滑）
            break;
        }
    }

    const quint32 completedId = removeCompletedTodos(onlineUserSet());  // 檢查是否所有在線成員都按完成並移除
    broadcastTodoList(completedId);                                     // 全量廣播（若有移除，Client 會自動把下方項目往上移）
    if (completedId != 0)
        emitLog(QStringLiteral("[待辦結案] 項目 #%1 已由全員完成並移除").arg(completedId));
}

void ServerCore::handlePomodoroControlReq(QTcpSocket *socket, const QByteArray &payload) // 控制同步番茄鐘
{
    QDataStream in(payload);
    Protocol::initStream(in);
    quint8 rawAction = 0;                                               // 操作指令代碼
    quint32 focusSec = 0;                                               // 可選的自訂專注秒數（0 表不變更）
    quint32 breakSec = 0;                                               // 可選的自訂休息秒數（0 表不變更）
    in >> rawAction >> focusSec >> breakSec;
    if (in.status() != QDataStream::Ok)
        return;

    if (focusSec > 0)                                                   // 若有指定則更新預設專注長度
        m_pomodoro.focusDurationSec = focusSec;
    if (breakSec > 0)                                                   // 若有指定則更新預設休息長度
        m_pomodoro.breakDurationSec = breakSec;

    const auto action = static_cast<Protocol::PomodoroAction>(rawAction); // 轉成強型別操作指令
    auto currentDuration = [&]() -> quint32 {                           // 區域 Lambda：回傳目前階段對應的標準總秒數
        if (m_pomodoro.demoFastMode)                                    // 若開啟快轉模式，統一用 10 秒
            return kDemoFastSec;
        return m_pomodoro.phase == Protocol::PomodoroPhase::Break
                   ? m_pomodoro.breakDurationSec
                   : m_pomodoro.focusDurationSec;
    };

    switch (action) {                                                   // 執行對應動作
    case Protocol::PomodoroAction::Start:                               // 開始倒數
        if (m_pomodoro.phase == Protocol::PomodoroPhase::Idle || m_pomodoro.remainingSec == 0) {
            if (m_pomodoro.phase == Protocol::PomodoroPhase::Idle)
                m_pomodoro.phase = Protocol::PomodoroPhase::Focus;
            m_pomodoro.remainingSec = currentDuration();
        }
        m_pomodoro.running = true;
        break;
    case Protocol::PomodoroAction::Pause:                               // 暫停倒數（保留剩餘秒數）
        m_pomodoro.running = false;
        break;
    case Protocol::PomodoroAction::Reset:                               // 停止並重設回專注階段滿時間
        m_pomodoro.running = false;
        m_pomodoro.phase = Protocol::PomodoroPhase::Focus;
        m_pomodoro.remainingSec = currentDuration();
        break;
    case Protocol::PomodoroAction::SwitchPhase:                         // 手動在專注與休息之間切換
        m_pomodoro.phase = (m_pomodoro.phase == Protocol::PomodoroPhase::Break)
                               ? Protocol::PomodoroPhase::Focus
                               : Protocol::PomodoroPhase::Break;
        m_pomodoro.remainingSec = currentDuration();
        break;
    case Protocol::PomodoroAction::ToggleDemoFast:                      // 切換 10 秒快轉模式並重設當前階段秒數
        m_pomodoro.demoFastMode = !m_pomodoro.demoFastMode;
        if (m_pomodoro.phase == Protocol::PomodoroPhase::Idle)
            m_pomodoro.phase = Protocol::PomodoroPhase::Focus;
        m_pomodoro.remainingSec = currentDuration();
        break;
    }

    broadcastPomodoroState();                                           // 立即廣播給所有客戶端同步畫面
    emitLog(QStringLiteral("[番茄鐘] %1 執行操作（快轉=%2，剩餘=%3 秒）")
                .arg(m_clients[socket].info.name,
                     m_pomodoro.demoFastMode ? QStringLiteral("開") : QStringLiteral("關"))
                .arg(m_pomodoro.remainingSec));
}

void ServerCore::onPomodoroTick()                                       // 每秒觸發一次的倒數邏輯
{
    if (!m_pomodoro.running)                                            // 暫停中不做任何更新
        return;

    if (m_pomodoro.remainingSec > 0)                                    // 剩餘秒數大於 0 就減 1 秒
        --m_pomodoro.remainingSec;

    if (m_pomodoro.remainingSec == 0) {                                 // 倒數歸零時自動切換階段
        if (m_pomodoro.phase == Protocol::PomodoroPhase::Focus) {       // 專注結束 -> 進入休息
            ++m_pomodoro.completedRounds;                               // 累計完成一輪專注
            m_pomodoro.phase = Protocol::PomodoroPhase::Break;
            m_pomodoro.remainingSec =
                m_pomodoro.demoFastMode ? kDemoFastSec : m_pomodoro.breakDurationSec;
            broadcastSystemNotice(QStringLiteral("專注時間結束，進入休息階段。"));
        } else {                                                        // 休息結束 -> 回到專注
            m_pomodoro.phase = Protocol::PomodoroPhase::Focus;
            m_pomodoro.remainingSec =
                m_pomodoro.demoFastMode ? kDemoFastSec : m_pomodoro.focusDurationSec;
            broadcastSystemNotice(QStringLiteral("休息結束，開始新一輪專注。"));
        }
    }

    broadcastPomodoroState();                                           // 由伺服器每秒統一廣播，確保所有視窗不會計時漂移
}

void ServerCore::sendPacket(QTcpSocket *socket,                         // 單點傳送封包輔助函式
                            Protocol::PacketType type,
                            const QByteArray &payload)
{
    if (!socket || socket->state() != QAbstractSocket::ConnectedState)  // 確認連線存活才寫入
        return;
    socket->write(Protocol::packPacket(type, payload));                 // 打包加標頭後送出
}

void ServerCore::broadcastPacket(Protocol::PacketType type,             // 廣播封包輔助函式
                                 const QByteArray &payload,
                                 QTcpSocket *exclude)
{
    const QByteArray frame = Protocol::packPacket(type, payload);       // 只打包一次重複使用，減少 CPU 開銷
    for (auto it = m_clients.constBegin(); it != m_clients.constEnd(); ++it) {
        if (it.value().joined && it.key() != exclude &&                 // 只送給已加入且未被排除的連線
            it.key()->state() == QAbstractSocket::ConnectedState) {
            it.key()->write(frame);
        }
    }
}

void ServerCore::broadcastSystemNotice(const QString &text)             // 廣播系統通知
{
    QByteArray payload;
    QDataStream out(&payload, QIODevice::WriteOnly);
    Protocol::initStream(out);
    out << text;
    broadcastPacket(Protocol::PacketType::SystemNotice, payload);
}

void ServerCore::broadcastUserList()                                    // 廣播線上成員與個人狀態
{
    QList<Protocol::UserInfo> list;
    for (auto it = m_clients.constBegin(); it != m_clients.constEnd(); ++it) {
        if (it.value().joined)
            list.append(it.value().info);
    }

    QByteArray payload;
    QDataStream out(&payload, QIODevice::WriteOnly);
    Protocol::initStream(out);
    out << list;
    broadcastPacket(Protocol::PacketType::UserListSync, payload);
}

void ServerCore::broadcastTodoList(quint32 justCompletedId)             // 全量廣播待辦清單
{
    QByteArray payload;
    QDataStream out(&payload, QIODevice::WriteOnly);
    Protocol::initStream(out);
    out << m_todos << onlineUserSet() << justCompletedId;               // 一併帶上目前在線名單作為分母參考
    broadcastPacket(Protocol::PacketType::TodoSyncList, payload);
}

void ServerCore::broadcastPomodoroState()                               // 廣播番茄鐘狀態
{
    QByteArray payload;
    QDataStream out(&payload, QIODevice::WriteOnly);
    Protocol::initStream(out);
    out << m_pomodoro;
    broadcastPacket(Protocol::PacketType::PomodoroSync, payload);
}

void ServerCore::broadcastFileAck(quint32 fileId)                       // 廣播特定檔案已讀進度
{
    auto it = m_storedFiles.constFind(fileId);
    if (it == m_storedFiles.constEnd())
        return;

    QByteArray payload;
    QDataStream out(&payload, QIODevice::WriteOnly);
    Protocol::initStream(out);
    out << fileId << it.value().openedUsers << it.value().targetUsers;
    broadcastPacket(Protocol::PacketType::FileAckSync, payload);
}

void ServerCore::sendStoredFileChunks(quint32 fileId, QTcpSocket *target) // 將已存檔檔案切塊送給目標客戶端
{
    auto it = m_storedFiles.constFind(fileId);
    if (it == m_storedFiles.constEnd() || !target)
        return;

    QFile file(it.value().storedPath);                                  // 開啟伺服器磁碟暫存檔
    if (!file.open(QIODevice::ReadOnly))
        return;

    const quint64 fileSize = static_cast<quint64>(file.size());         // 取得檔案實際總大小
    if (fileSize == 0)
        return;

    const quint32 totalChunks = static_cast<quint32>(                   // 計算總分塊數
        (fileSize + Protocol::kFileChunkSize - 1) / Protocol::kFileChunkSize);

    for (quint32 idx = 0; idx < totalChunks; ++idx) {                   // 逐塊讀取 64 KB 並送出
        const QByteArray chunk = file.read(Protocol::kFileChunkSize);
        QByteArray payload;
        QDataStream out(&payload, QIODevice::WriteOnly);
        Protocol::initStream(out);
        out << fileId << idx << totalChunks << chunk;
        sendPacket(target, Protocol::PacketType::FileChunk, payload);
    }
}

QSet<QString> ServerCore::onlineUserSet() const                         // 取得目前線上暱稱集合
{
    QSet<QString> set;
    for (auto it = m_clients.constBegin(); it != m_clients.constEnd(); ++it) {
        if (it.value().joined)
            set.insert(it.value().info.name);
    }
    return set;
}

QTcpSocket *ServerCore::findSocketByName(const QString &name) const     // 不分大小寫以暱稱查找 socket
{
    for (auto it = m_clients.constBegin(); it != m_clients.constEnd(); ++it) {
        if (it.value().joined && it.value().info.name.compare(name, Qt::CaseInsensitive) == 0)
            return it.key();
    }
    return nullptr;
}

bool ServerCore::isTodoAllCompleted(const Protocol::TodoItem &item,     // 判斷待辦是否全員完成
                                    const QSet<QString> &onlineUsers) const
{
    if (onlineUsers.isEmpty() || item.doneUsers.isEmpty())              // 沒人在線或無人勾選時，不可誤判為已完成
        return false;

    for (const QString &user : std::as_const(onlineUsers)) {            // 只要還有任何一位在線成員未按下完成
        if (!item.doneUsers.contains(user))
            return false;                                               // 就繼續保留在清單中
    }
    return true;                                                        // 所有在線成員皆已確認完成
}

quint32 ServerCore::removeCompletedTodos(const QSet<QString> &onlineUsers) // 清除已全員完成的待辦
{
    quint32 completedId = 0;                                            // 紀錄剛結案的待辦 ID（0 代表無）
    for (auto it = m_todos.begin(); it != m_todos.end();) {
        if (isTodoAllCompleted(*it, onlineUsers)) {                     // 條件成立則移除該筆
            completedId = it->id;
            it = m_todos.erase(it);                                     // 安全刪除並取得下一個有效迭代器
        } else {
            ++it;
        }
    }
    return completedId;
}

void ServerCore::emitLog(const QString &text)                           // 加上 HH:mm:ss 時間戳記後發出日誌
{
    const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
    emit logMessage(QStringLiteral("[%1] %2").arg(ts, text));
}

// =========================================================================
// ServerWindow（純 C++ 伺服器監控介面）
// =========================================================================
ServerWindow::ServerWindow(QWidget *parent)                             // ServerWindow 建構函式
    : QWidget(parent)
    , m_core(new ServerCore(this))                                      // 建立核心邏輯物件（隨視窗一起釋放）
{
    setWindowTitle(QStringLiteral("chat - Server"));                    // 設定視窗標題
    resize(760, 480);                                                   // 設定預設視窗大小

    m_statusLabel = new QLabel(this);                                   // 建立監聽位址顯示標籤
    m_statusLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);  // 允許用滑鼠反白複製區網 IP 給別人連

    m_countLabel = new QLabel(QStringLiteral("在線成員：0 人"), this);   // 初始化線上人數標籤

    m_userList = new QListWidget(this);                                 // 建立左側線上成員列表
    m_userList->setMaximumWidth(180);                                   // 限制最大寬度，把空間留給日誌區

    m_logView = new QPlainTextEdit(this);                               // 建立右側事件日誌顯示區
    m_logView->setReadOnly(true);                                       // 設為唯讀防止誤改
    m_logView->setMaximumBlockCount(1000);                              // 最多保留 1000 行日誌避免長時間執行吃記憶體

    auto *openDirBtn = new QPushButton(QStringLiteral("開啟暫存資料夾"), this); // 開啟暫存目錄按鈕
    auto *clearLogBtn = new QPushButton(QStringLiteral("清空日誌"), this);      // 清空日誌按鈕

    auto *topLayout = new QHBoxLayout();                                // 頂部列：位址 + 兩顆按鈕
    topLayout->addWidget(m_statusLabel, 1);                             // stretch=1 讓位址佔滿剩餘寬度
    topLayout->addWidget(openDirBtn);
    topLayout->addWidget(clearLogBtn);

    auto *leftLayout = new QVBoxLayout();                               // 左欄：人數標籤 + 成員清單
    leftLayout->addWidget(m_countLabel);
    leftLayout->addWidget(m_userList, 1);

    auto *bodyLayout = new QHBoxLayout();                               // 主體區：左欄 + 右側日誌
    bodyLayout->addLayout(leftLayout);
    bodyLayout->addWidget(m_logView, 1);

    auto *rootLayout = new QVBoxLayout(this);                           // 最外層垂直排版並綁定到本視窗
    rootLayout->addLayout(topLayout);
    rootLayout->addLayout(bodyLayout, 1);

    connect(m_core, &ServerCore::logMessage, this, [this](const QString &msg) { // 收到新日誌就附加顯示
        m_logView->appendPlainText(msg);
    });
    connect(m_core, &ServerCore::userListChanged, this, [this](const QStringList &users) { // 人數變動更新列表
        m_countLabel->setText(QStringLiteral("在線成員：%1 人").arg(users.size()));
        m_userList->clear();
        m_userList->addItems(users);
    });
    connect(clearLogBtn, &QPushButton::clicked, m_logView, &QPlainTextEdit::clear); // 點按鈕清空日誌
    connect(openDirBtn, &QPushButton::clicked, this, [this]() {         // 點按鈕用檔案總管打開暫存資料夾
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_core->storageDir()));
    });

    if (m_core->start(Protocol::kDefaultPort)) {                        // 視窗開啟時立即嘗試啟動監聽
        m_statusLabel->setText(QStringLiteral("監聽中 ｜ %1")
                                   .arg(collectListeningAddresses(m_core->serverPort())));
    } else {
        m_statusLabel->setText(QStringLiteral("監聽失敗（請確認 Port %1 未被佔用）")
                                   .arg(Protocol::kDefaultPort));
    }
}

QString ServerWindow::collectListeningAddresses(quint16 port) const     // 收集本機所有可用連線位址
{
    QStringList addrs;
    addrs.append(QStringLiteral("127.0.0.1:%1").arg(port));             // 固定先列出單機測試用的本機位址
    const QList<QHostAddress> all = QNetworkInterface::allAddresses();  // 取得本機所有網路介面位址
    for (const QHostAddress &addr : all) {
        if (addr.protocol() == QAbstractSocket::IPv4Protocol && addr != QHostAddress::LocalHost) // 只挑非 loopback 的 IPv4
            addrs.append(QStringLiteral("%1:%2").arg(addr.toString()).arg(port));
    }
    return addrs.join(QStringLiteral(" / "));                           // 用斜線串接方便直接對照連線
}

int main(int argc, char *argv[])                                        // chat_server 程式進入點
{
    QApplication app(argc, argv);                                       // 初始化 Qt 應用程式物件
    ServerWindow window;                                                // 建立伺服器監控視窗
    window.show();                                                      // 顯示視窗
    return app.exec();                                                  // 進入 Qt 事件迴圈直到視窗關閉
}
