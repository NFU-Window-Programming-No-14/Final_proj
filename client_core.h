#ifndef CLIENT_CORE_H                                                   // 標頭檔保護巨集開始，避免重複引入造成編譯錯誤
#define CLIENT_CORE_H                                                   // 定義標頭檔保護巨集

#include <QByteArray>                                                   // 引入位元組陣列類別，存放封包與接收緩衝區
#include <QFile>                                                        // 引入檔案讀寫類別（FileTransfer 的 shared_ptr<QFile> 使用）
#include <QHash>                                                        // 引入雜湊表容器，快速查詢檔案狀態與上傳任務
#include <QObject>                                                      // 引入 Qt 物件基底類別（支援 Signal/Slot）
#include <QSet>                                                         // 引入集合容器（去重），存放分塊索引與已讀/目標名單
#include <QString>                                                      // 引入 Qt 字串類別（UTF-16，原生支援中文）
#include <QTimer>                                                       // 引入計時器標頭（保留供後續延伸使用）
#include <memory>                                                       // 引入 std::shared_ptr 智慧指標自動管理檔案資源
#include "protocol.h"                                                   // 引入共用封包協定與資料結構

class QTcpSocket;                                                       // 前向宣告 QTcpSocket，減少標頭相依並加速編譯

namespace MessageFormatter {                                            // 訊息排版工具命名空間（對應 Markdown 與 cpp 上色）

QString toHtml(const QString &rawText);                                 // 將原始純文字（含 ```cpp、**、*、==）轉成安全 HTML
QString highlightCppCode(const QString &code);                          // 將 C++ 程式碼進行語法上色並包進深色等寬區塊
QString formatInlineMarkdown(const QString &text);                      // 跳脫 HTML 後處理粗斜體、粗體、斜體、螢光底與換行
bool isImportantMessage(const Protocol::ChatMessage &msg);              // 判斷是否為重點訊息（供「一鍵只看重點」篩選）

} // namespace MessageFormatter                                         // 結束 MessageFormatter 命名空間

class FileTransfer : public QObject                                     // 獨立檔案傳輸管理類別（負責獨立資料夾與 64 KB 分塊）
{
    Q_OBJECT                                                            // 啟用 Qt Signal/Slot 機制

public:
    explicit FileTransfer(QObject *parent = nullptr);                   // 建構函式，傳入父物件以利自動釋放記憶體
    ~FileTransfer() override;                                           // 解構函式，結束時關閉尚未寫完的檔案控制代碼

    void setUserName(const QString &userName);                          // 依暱稱建立專屬接收資料夾 downloads_<userName>/（防多開互蓋）
    void reset();                                                       // 斷線重連時清理進行中任務、暫存檔與中繼資料
    QString downloadDir() const { return m_downloadDir; }               // 取得目前這個客戶端專屬的下載資料夾路徑

    void startUpload(const QString &localPath,                          // 發起上傳流程（先送 FileUploadStartReq 申請 ID 與版號）
                     const QString &note = {},                          // 選填：簡短上傳備註（例如「標註回覆」）
                     const QString &overrideFileName = {});             // 選填：覆寫邏輯檔名（繪圖回傳時沿用原檔名讓版號自動 +1）
    void handleUploadStartResp(const QString &tempId,                   // 處理伺服器核准上傳回應，開始讀取並切塊送出
                               quint32 fileId,                          // 伺服器配發的唯一檔案編號
                               quint32 version,                         // 伺服器自動遞增計算出的版號
                               bool ok,                                 // 是否允許上傳
                               const QString &reason);                  // 若被拒絕，伺服器回傳的原因文字
    void handleFileMeta(const Protocol::FileMeta &meta);                // 登錄伺服器廣播的新檔案中繼資料
    void handleFileChunk(quint32 fileId,                                // 接收並依偏移量寫入單一 64 KB 檔案分塊
                         quint32 chunkIndex,                            // 目前分塊索引（從 0 起算）
                         quint32 totalChunks,                           // 總分塊數量
                         const QByteArray &data);                       // 本分塊的原始位元組資料

    bool hasMeta(quint32 fileId) const { return m_metas.contains(fileId); } // 檢查是否已知該 fileId 的檔案資訊
    Protocol::FileMeta meta(quint32 fileId) const { return m_metas.value(fileId); } // 取得指定 fileId 的中繼資料複本
    bool hasLocalFile(quint32 fileId) const;                            // 檢查本地是否已有該檔案且硬碟檔案仍存在
    QString localFilePath(quint32 fileId) const { return m_localPaths.value(fileId); } // 取得該檔案在本機的完整路徑

    void requestOpenFile(quint32 fileId);                               // 點擊卡片「開啟」時呼叫，成功開啟後才觸發 fileOpened

signals:                                                                // 對外通知 ClientController 的信號
    void packetReady(Protocol::PacketType type, const QByteArray &payload); // 產生要送給伺服器的封包（解耦 Socket）
    void uploadProgress(quint32 fileId, quint64 sentBytes, quint64 totalBytes); // 上傳進度更新（已送出 bytes / 總大小）
    void downloadProgress(quint32 fileId, quint32 receivedChunks, quint32 totalChunks); // 下載進度更新（已收分塊 / 總分塊）
    void fileReady(quint32 fileId, const QString &localPath);           // 檔案已完整存至本機，可以隨時點開
    void fileOpened(quint32 fileId);                                    // 確實由使用者點開後才發出（轉為 FileOpenAckReq）
    void downloadNeeded(quint32 fileId);                                // 本地缺檔時發出（晚加入者點開時自動觸發補抓）
    void openImageRequested(const Protocol::FileMeta &meta, const QString &localPath); // 若為圖片，要求 UI 開啟內建繪圖視窗
    void transferError(const QString &message);                         // 上傳或下載過程發生錯誤時發出提示訊息

private:
    struct PendingUpload {                                              // 等待伺服器核准中的上傳任務暫存資訊
        QString localPath;                                              // 欲上傳的本機原檔完整路徑
        QString logicalFileName;                                        // 送給伺服器的邏輯檔名（決定版本遞增歸屬）
        QString note;                                                   // 隨檔案附帶的備註文字
        quint64 fileSize = 0;                                           // 檔案位元組總大小
    };

    struct IncomingTransfer {                                           // 正在背景接收分塊寫檔中的下載任務
        QString savePath;                                               // 本地存檔路徑（含版號避免覆蓋）
        std::shared_ptr<QFile> file;                                    // 寫檔控制代碼（shared_ptr 支援 QHash 拷貝）
        quint32 totalChunks = 0;                                        // 預期總分塊數
        QSet<quint32> receivedChunks;                                   // 已寫入完成的區塊編號集合（去重防重複計算）
    };

    static QString sanitizeDirSuffix(const QString &name);              // 清理暱稱中的非法路徑字元，用來組資料夾名稱

    QString m_downloadDir;                                              // 本機專屬下載資料夾路徑
    QHash<QString, PendingUpload> m_pendingUploads;                     // tempId -> 等待核准上傳任務對照表
    QHash<quint32, Protocol::FileMeta> m_metas;                         // fileId -> 檔案中繼資訊表
    QHash<quint32, QString> m_localPaths;                               // fileId -> 本機可用檔案路徑表（含上傳者自己的原檔）
    QHash<quint32, IncomingTransfer> m_incoming;                        // fileId -> 正在接收中的下載任務表
};

class ClientController : public QObject                                 // 客戶端網路控制器（負責 TCP 連線與封包雙向轉接）
{
    Q_OBJECT                                                            // 啟用 Qt Signal/Slot 機制

public:
    explicit ClientController(QObject *parent = nullptr);               // 建構函式，建立 Socket 與 FileTransfer 並串接信號

    void connectToServer(const QString &host, quint16 port, const QString &userName); // 連線伺服器並暫存欲申請的暱稱
    void disconnectFromServer();                                        // 主動中斷與伺服器的連線
    bool isConnected() const { return m_joined; }                       // 是否已成功通過 JoinResp 驗證加入聊天室
    QString userName() const { return m_userName; }                     // 取得目前經伺服器核准的暱稱
    QString downloadDir() const { return m_fileTransfer->downloadDir(); } // 取得下載資料夾路徑（供標註存檔暫存用）

    void sendChat(const QString &content);                              // 傳送聊天文字訊息
    void sendStatus(const QString &statusText);                         // 更新個人自訂狀態文字
    void sendTyping(bool isTyping);                                     // 回報目前是否正在輸入文字
    void toggleBookmark(quint32 msgId, bool bookmarked);                // 切換指定訊息的重點書籤狀態

    void uploadFile(const QString &localPath,                           // 轉呼叫 FileTransfer 啟動上傳
                    const QString &note = {},                           // 選填備註
                    const QString &overrideFileName = {});              // 選填邏輯檔名（標註回傳時保持原檔名）
    void openFile(quint32 fileId);                                      // 轉呼叫 FileTransfer 點開檔案（觸發已讀回報）
    void remindUnreadFile(quint32 fileId);                              // 要求伺服器提醒尚未點開此檔的成員

    void addTodo(const QString &text);                                  // 新增群組待辦事項
    void toggleTodo(quint32 todoId, bool done);                         // 勾選或取消完成自己的待辦項目
    void controlPomodoro(Protocol::PomodoroAction action);              // 送出番茄鐘控制指令（開始/暫停/重設/切換/快轉）

signals:                                                                // 對外通知 UI（MainWindow）更新畫面
    void joined(const QString &userName);                               // 成功加入聊天室
    void joinRejected(const QString &reason);                           // 暱稱空白或重複被伺服器拒絕
    void disconnected();                                                // 已與伺服器斷線
    void connectionError(const QString &message);                       // TCP 層連線錯誤訊息

    void userListUpdated(const QList<Protocol::UserInfo> &users);       // 收到最新線上成員清單（含狀態與輸入中）
    void systemNoticeReceived(const QString &text);                     // 收到系統公告文字
    void chatMessageReceived(const Protocol::ChatMessage &msg);         // 收到新聊天訊息或歷史回放訊息
    void bookmarkUpdated(quint32 msgId, bool bookmarked, const QString &byUser); // 收到書籤變更同步

    void fileAddedOrUpdated(const Protocol::FileMeta &meta,             // 新檔案抵達或檔案已讀名單更新
                            const QSet<QString> &openedUsers,           // 已實際點開的成員集合
                            const QSet<QString> &targetUsers);          // 應該點開的目標成員集合（排除上傳者）
    void fileTransferProgress(quint32 fileId, int percent, bool isUpload); // 檔案上傳/接收百分比進度（0~100）
    void openImageRequested(const Protocol::FileMeta &meta, const QString &localPath); // 轉發給 UI 開啟圖片標註視窗
    void fileRemindReceived(quint32 fileId,                             // 收到其他人發送的「提醒點開未讀檔」通知
                            const QString &fileName,                    // 檔名
                            quint32 version,                            // 版號
                            const QString &fromUser);                   // 誰發出的提醒
    void fileError(const QString &message);                             // 轉發檔案操作錯誤提示

    void todoListUpdated(const QList<Protocol::TodoItem> &items,        // 收到完整同步的待辦清單
                         const QSet<QString> &onlineUsers,              // 伺服器當下在線成員（用來計算「缺誰」）
                         quint32 justCompletedId);                      // 剛達成全員完成並被移除的待辦 ID（0 表無）
    void pomodoroUpdated(const Protocol::PomodoroState &state);         // 收到最新同步的番茄鐘狀態

private slots:                                                          // 內部 Socket 與 FileTransfer 事件槽
    void onSocketConnected();                                           // TCP 握手完成後自動送出 JoinReq
    void onSocketDisconnected();                                        // TCP 中斷後重設狀態並通知 UI
    void onSocketReadyRead();                                           // 有資料抵達時累積進緩衝區並迴圈拆包
    void onSocketError();                                               // 捕捉網路錯誤（如連線被拒、逾時）
    void onFileReady(quint32 fileId, const QString &localPath);         // 補抓下載完成後，若使用者有排隊開啟則自動開檔

private:
    void sendPacket(Protocol::PacketType type, const QByteArray &payload = {}); // 打包並透過 TCP Socket 送出封包
    void handlePacket(Protocol::PacketType type, const QByteArray &payload);    // 依封包型態分流解析 S->C 封包
    void emitFileState(quint32 fileId);                                 // 統一彙整並發出某檔案的完整狀態信號

    QTcpSocket *m_socket = nullptr;                                     // 客戶端唯一的 TCP 連線物件
    FileTransfer *m_fileTransfer = nullptr;                             // 內建檔案傳輸模組
    QByteArray m_recvBuffer;                                            // TCP 接收緩衝區（處理黏包與半包）

    QString m_pendingUserName;                                          // 等待伺服器核准的申請暱稱
    QString m_userName;                                                 // 已核准的正式暱稱
    bool m_joined = false;                                              // 是否已完成加入程序

    QHash<quint32, Protocol::FileMeta> m_fileMetas;                     // fileId -> 檔案中繼資訊快取
    QHash<quint32, QSet<QString>> m_fileTargets;                        // fileId -> 應點開確認的目標名單快取
    QHash<quint32, QSet<QString>> m_fileOpened;                         // fileId -> 已實際點開確認的名單快取
    QSet<quint32> m_pendingOpenAfterDownload;                           // 補抓完成後要立即自動打開的 fileId 集合
};

#endif // CLIENT_CORE_H                                                 // 結束標頭檔保護
