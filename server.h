#ifndef SERVER_H                                                        // 標頭檔保護巨集開始
#define SERVER_H                                                        // 定義巨集標記

#include <QFile>                                                        // 引入 QFile（ActiveUpload 的 shared_ptr<QFile> 使用）
#include <QHash>                                                        // 引入雜湊表容器，快速以 socket / fileId / 檔名查詢
#include <QList>                                                        // 引入串列容器，保存歷史訊息與待辦順序
#include <QObject>                                                      // 引入 Qt 物件基底類別（支援 Signal/Slot）
#include <QSet>                                                         // 引入集合容器（線上名單、已讀名單、完成名單）
#include <QString>                                                      // 引入 Qt 字串類別
#include <QWidget>                                                      // 引入視窗基底類別（ServerWindow 繼承）
#include <memory>                                                       // 引入 std::shared_ptr 智慧指標自動釋放檔案物件
#include "protocol.h"                                                   // 引入共用封包協定與資料結構

class QLabel;                                                           // 前向宣告：加快編譯並減少標頭相依
class QListWidget;                                                      // 前向宣告：線上成員列表元件
class QPlainTextEdit;                                                   // 前向宣告：純文字伺服器日誌元件
class QTcpServer;                                                       // 前向宣告：TCP 監聽伺服器物件
class QTcpSocket;                                                       // 前向宣告：單一客戶端連線 socket
class QTimer;                                                           // 前向宣告：每秒觸發番茄鐘倒數計時器

class ServerCore : public QObject                                       // 伺服器核心邏輯類別（與 UI 分離）
{
    Q_OBJECT                                                            // 啟用 Qt Signal/Slot 機制（必要）

public:
    explicit ServerCore(QObject *parent = nullptr);                     // 建構函式，接受父物件以利自動記憶體管理
    ~ServerCore() override;                                             // 解構函式，結束時安全關閉所有連線與檔案

    bool start(quint16 port = Protocol::kDefaultPort);                  // 啟動 TCP 監聽指定 Port，成功回傳 true
    void stop();                                                        // 停止伺服器並清理全部上傳暫存與連線
    bool isListening() const;                                           // 查詢目前是否正在監聽中
    quint16 serverPort() const;                                         // 取得目前實際監聽的通訊埠
    QString storageDir() const { return m_storageDir; }                 // 取得伺服器檔案中繼暫存資料夾路徑
    QStringList onlineUserNames() const;                                // 取得已排序的線上成員暱稱清單（供介面顯示）

signals:                                                                // 對外發出的信號（通知 ServerWindow 更新）
    void logMessage(const QString &msg);                                // 新增一筆事件日誌信號
    void userListChanged(const QStringList &users);                     // 在線成員名單變動信號

private slots:                                                          // 內部事件處理槽
    void onNewConnection();                                             // 有新客戶端連入 TCP 監聽埠時觸發
    void onClientReadyRead();                                           // 某個客戶端有資料可讀時觸發
    void onClientDisconnected();                                        // 某個客戶端斷線時觸發
    void onPomodoroTick();                                              // 番茄鐘計時器每秒觸發一次

private:
    struct ClientSession {                                              // 記錄單一客戶端的連線狀態與資料
        QTcpSocket *socket = nullptr;                                   // 對應的 TCP Socket 指標
        QByteArray recvBuffer;                                          // 該連線專屬的接收緩衝區（防多人資料交錯）
        bool joined = false;                                            // 是否已通過暱稱檢查正式加入聊天室
        Protocol::UserInfo info;                                        // 該成員的暱稱、狀態與輸入中旗標
    };

    struct ActiveUpload {                                               // 記錄尚未接收完畢的上傳中檔案
        QTcpSocket *uploaderSocket = nullptr;                           // 記錄是誰正在上傳（若斷線可清掉殘檔）
        Protocol::FileMeta meta;                                        // 該檔案的中繼資訊
        QString storedPath;                                             // 伺服器硬碟暫存完整路徑
        std::shared_ptr<QFile> file;                                    // 寫檔指標（用 shared_ptr 滿足 QHash 可拷貝需求）
        quint32 totalChunks = 0;                                        // 預期總分塊數
        QSet<quint32> receivedChunks;                                   // 已收到的分塊索引集合（防止重複計數）
    };

    struct StoredFile {                                                 // 記錄已完整落盤的共享檔案
        Protocol::FileMeta meta;                                        // 檔案中繼資料（檔名、版號、備註等）
        QString storedPath;                                             // 伺服器磁碟上的實際檔名路徑
        QSet<QString> targetUsers;                                      // 應點開確認的目標成員集合（不含上傳者）
        QSet<QString> openedUsers;                                      // 已經點開過的成員集合
    };

    void handlePacket(QTcpSocket *socket,                               // 依據封包型態分流至對應的 handle* 函式
                      Protocol::PacketType type,
                      const QByteArray &payload);
    void handleJoinReq(QTcpSocket *socket, const QByteArray &payload);          // 處理加入申請與初始全狀態同步
    void handleStatusUpdateReq(QTcpSocket *socket, const QByteArray &payload);  // 處理個人狀態文字更新
    void handleTypingReq(QTcpSocket *socket, const QByteArray &payload);        // 處理正在輸入提示切換
    void handleChatSendReq(QTcpSocket *socket, const QByteArray &payload);      // 處理聊天訊息廣播與歷史留存
    void handleBookmarkToggle(QTcpSocket *socket, const QByteArray &payload);   // 處理重點書籤標記切換
    void handleFileUploadStartReq(QTcpSocket *socket, const QByteArray &payload); // 處理檔案上傳申請與版號分配
    void handleFileChunk(QTcpSocket *socket, const QByteArray &payload);        // 處理單塊檔案資料寫入與完成分發
    void handleFileDownloadReq(QTcpSocket *socket, const QByteArray &payload);  // 處理補抓檔案請求
    void handleFileOpenAckReq(QTcpSocket *socket, const QByteArray &payload);   // 處理點開檔案已讀回報
    void handleFileRemindReq(QTcpSocket *socket, const QByteArray &payload);    // 處理提醒未開啟成員
    void handleTodoAddReq(QTcpSocket *socket, const QByteArray &payload);       // 處理新增待辦項目
    void handleTodoToggleReq(QTcpSocket *socket, const QByteArray &payload);    // 處理勾選/取消完成待辦
    void handlePomodoroControlReq(QTcpSocket *socket, const QByteArray &payload); // 處理番茄鐘操作指令

    void sendPacket(QTcpSocket *socket,                                 // 傳送單一封包給指定客戶端
                    Protocol::PacketType type,
                    const QByteArray &payload = {});
    void broadcastPacket(Protocol::PacketType type,                     // 廣播封包給全部已加入成員（可排除指定 socket）
                         const QByteArray &payload = {},
                         QTcpSocket *exclude = nullptr);
    void broadcastSystemNotice(const QString &text);                    // 廣播系統通知文字
    void broadcastUserList();                                           // 廣播最新成員名單與狀態
    void broadcastTodoList(quint32 justCompletedId = 0);                // 廣播完整待辦清單（附帶剛結案的 ID）
    void broadcastPomodoroState();                                      // 廣播最新番茄鐘倒數狀態
    void broadcastFileAck(quint32 fileId);                              // 廣播指定檔案的最新已讀名單
    void sendStoredFileChunks(quint32 fileId, QTcpSocket *target);      // 將已落盤檔案切塊傳給指定客戶端

    QSet<QString> onlineUserSet() const;                                // 取得目前已加入成員的暱稱集合
    QTcpSocket *findSocketByName(const QString &name) const;            // 依暱稱（不分大小寫）反查對應 socket
    bool isTodoAllCompleted(const Protocol::TodoItem &item,             // 判斷單筆待辦是否已由所有在線者完成
                            const QSet<QString> &onlineUsers) const;
    quint32 removeCompletedTodos(const QSet<QString> &onlineUsers);     // 移除全部已達成全員完成的待辦項目
    void emitLog(const QString &text);                                  // 加上時間戳記後發出 logMessage 信號

    QTcpServer *m_server = nullptr;                                     // TCP 伺服器實例
    QTimer *m_pomodoroTimer = nullptr;                                  // 番茄鐘每秒計時器
    QString m_storageDir;                                               // 暫存目錄路徑（server_storage）

    QHash<QTcpSocket *, ClientSession> m_clients;                       // 所有連線中的客戶端狀態對照表
    QList<Protocol::ChatMessage> m_chatHistory;                         // 聊天室歷史訊息（供後加入者回放）
    QList<Protocol::TodoItem> m_todos;                                  // 目前尚未結案的待辦清單
    QHash<QString, quint32> m_fileVersions;                             // 小寫檔名 -> 目前最高版號對照表
    QHash<quint32, ActiveUpload> m_activeUploads;                       // 上傳中尚未收齊分塊的暫存任務表
    QHash<quint32, StoredFile> m_storedFiles;                           // 已完成上傳並可分發/追蹤已讀的檔案表
    Protocol::PomodoroState m_pomodoro;                                 // 目前全房共用番茄鐘狀態

    quint32 m_nextMsgId = 0;                                            // 訊息流水號計數器
    quint32 m_nextTodoId = 0;                                           // 待辦流水號計數器
    quint32 m_nextFileId = 0;                                           // 檔案流水號計數器
};

class ServerWindow : public QWidget                                     // 伺服器簡易監控視窗類別（純 C++ 無 .ui）
{
    Q_OBJECT                                                            // 啟用 Qt Signal/Slot 機制

public:
    explicit ServerWindow(QWidget *parent = nullptr);                   // 建構函式，建立介面並自動開始監聽

private:
    QString collectListeningAddresses(quint16 port) const;              // 列出本機 127.0.0.1 與所有區網 IPv4 位址

    ServerCore *m_core = nullptr;                                       // 內含的伺服器核心邏輯物件
    QLabel *m_statusLabel = nullptr;                                    // 頂部監聽 IP / Port 顯示標籤
    QLabel *m_countLabel = nullptr;                                     // 左上方線上人數標籤
    QListWidget *m_userList = nullptr;                                  // 左側線上成員清單元件
    QPlainTextEdit *m_logView = nullptr;                                // 右側唯讀事件日誌顯示區
};

#endif // SERVER_H                                                      // 結束標頭檔保護
