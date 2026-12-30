#ifndef PROTOCOL_H                                                      // 標頭檔保護巨集開始，避免同一編譯單元重複引入
#define PROTOCOL_H                                                      // 定義巨集標記

#include <QByteArray>                                                   // 引入位元組陣列類別，用來存放封包資料與接收緩衝區
#include <QDataStream>                                                  // 引入二進位序列化串流，處理跨平台型別讀寫
#include <QFileInfo>                                                    // 引入檔案資訊類別，用來擷取純檔名與副檔名
#include <QIODevice>                                                    // 引入 I/O 裝置旗標（例如 QIODevice::WriteOnly）
#include <QList>                                                        // 引入動態陣列容器，存放成員清單、待辦清單等
#include <QSet>                                                         // 引入集合容器（自動去重），存放已完成/已開啟成員名單
#include <QString>                                                      // 引入 Qt 字串類別（內部為 UTF-16，原生支援中文）
#include <QtGlobal>                                                     // 引入定寬整數型別（quint8/quint32/quint64/qint64）

namespace Protocol {                                                    // 建立 Protocol 命名空間，避免常數與函式名稱污染全域

// ---------- 協定常數 ----------
inline constexpr quint32 kHeaderSize = 5;                               // 固定封包標頭為 5 Bytes（4B 內容長度 + 1B 封包型態）
inline constexpr quint32 kMaxPayloadSize = 4u * 1024u * 1024u;          // 單一封包內容上限 4 MB，防止異常封包耗盡記憶體
inline constexpr quint32 kFileChunkSize = 64u * 1024u;                  // 檔案分塊傳輸大小 64 KB（遠小於 4 MB 封包上限，不會塞爆緩衝）
inline constexpr quint16 kDefaultPort = 45454;                          // 預設 TCP 監聽通訊埠
inline constexpr QDataStream::Version kStreamVersion = QDataStream::Qt_6_0; // 鎖定序列化格式版本，確保不同電腦編譯後讀寫一致

// ---------- 封包型態（用 quint8 節省空間，佔 1 Byte） ----------
enum class PacketType : quint8 {                                        // 定義強型別列舉代表每種封包用途
    // 0x01 ~ 0x0F：連線、名單、自訂狀態、正在輸入
    JoinReq          = 0x01,                                            // C->S 申請加入：{ QString 暱稱 }
    JoinResp         = 0x02,                                            // S->C 加入結果：{ bool 是否通過, QString 原因, QString 核准暱稱 }
    UserListSync     = 0x03,                                            // S->All 廣播線上名單：{ QList<UserInfo> 成員清單 }
    StatusUpdateReq  = 0x04,                                            // C->S 更新個人狀態文字：{ QString 狀態 }
    TypingReq        = 0x05,                                            // C->S 回報輸入狀態：{ bool 是否正在輸入 }
    SystemNotice     = 0x06,                                            // S->All 系統提示文字（進出通知、階段切換）：{ QString 訊息 }

    // 0x10 ~ 0x1F：聊天訊息、重點書籤
    ChatSendReq      = 0x10,                                            // C->S 傳送聊天訊息：{ QString 純文字內容 }
    ChatBroadcast    = 0x11,                                            // S->All 廣播聊天訊息：{ ChatMessage 訊息物件 }
    BookmarkToggle   = 0x12,                                            // C->S 切換重點書籤：{ quint32 msgId, bool 是否標記 }
    BookmarkSync     = 0x13,                                            // S->All 同步書籤狀態：{ quint32 msgId, bool 是否標記, QString 操作者 }

    // 0x20 ~ 0x2F：檔案傳輸、自動版號、點開才算已讀
    FileUploadStartReq  = 0x20,                                         // C->S 請求開始上傳：{ tempId, fileName, fileSize, note }
    FileUploadStartResp = 0x21,                                         // S->C 核准並配發 ID/版號：{ tempId, fileId, version, ok, reason }
    FileChunk           = 0x22,                                         // 雙向傳輸單一檔案分塊：{ fileId, chunkIndex, totalChunks, data }
    FileMetaBroadcast   = 0x23,                                         // S->All 廣播新檔案中繼資料：{ FileMeta, targetUsers }
    FileDownloadReq     = 0x24,                                         // C->S 主動要求補抓檔案分塊：{ quint32 fileId }
    FileOpenAckReq      = 0x25,                                         // C->S 使用者實際點開檔案後才回報已讀：{ quint32 fileId }
    FileAckSync         = 0x26,                                         // S->All 同步各檔案已開啟名單與應讀名單
    FileRemindReq       = 0x27,                                         // C->S 要求提醒尚未點開檔案的成員：{ quint32 fileId }
    FileRemindNotify    = 0x28,                                         // S->未讀者 推送提醒通知：{ fileId, fileName, version, fromUser }

    // 0x30 ~ 0x3F：全員完成才消失的待辦清單
    TodoAddReq       = 0x30,                                            // C->S 新增待辦項目：{ QString 內容 }
    TodoToggleReq    = 0x31,                                            // C->S 切換自己的完成狀態：{ quint32 todoId, bool 完成與否 }
    TodoSyncList     = 0x32,                                            // S->All 全量同步待辦清單：{ items, onlineUsers, justCompletedId }

    // 0x40 ~ 0x4F：同步番茄鐘
    PomodoroControlReq = 0x40,                                          // C->S 操作番茄鐘：{ action, focusSec, breakSec }
    PomodoroSync       = 0x41                                           // S->All 每秒或操作後廣播番茄鐘狀態：{ PomodoroState }
};

enum class PomodoroPhase : quint8 {                                     // 番茄鐘階段列舉
    Idle  = 0,                                                          // 閒置（尚未啟動或已重設前的初始狀態）
    Focus = 1,                                                          // 專注倒數階段
    Break = 2                                                           // 休息倒數階段
};

enum class PomodoroAction : quint8 {                                    // 番茄鐘控制指令列舉
    Start          = 0,                                                 // 開始倒數
    Pause          = 1,                                                 // 暫停倒數
    Reset          = 2,                                                 // 重設回專注階段初始時間
    SwitchPhase    = 3,                                                 // 手動切換專注 / 休息階段
    ToggleDemoFast = 4                                                  // 切換 10 秒快轉模式，方便 Demo 展示階段切換
};

enum class ExtractResult : quint8 {                                     // 拆包函式回傳結果列舉
    Ok           = 0,                                                   // 成功拆出一筆完整封包
    NeedMoreData = 1,                                                   // 資料尚未收齊（TCP 半包），需等待下次 readyRead
    InvalidFrame = 2                                                    // 長度超限或串流損壞，應中斷該連線避免異常
};

// ---------- 共用資料結構 ----------
struct UserInfo {                                                       // 線上成員資訊
    QString name;                                                       // 成員暱稱（全房唯一，用來當使用者識別鍵）
    QString statusText;                                                 // 自訂個人狀態文字（例如「除錯中」）
    bool isTyping = false;                                              // 是否正在輸入訊息
};

struct ChatMessage {                                                    // 單筆聊天訊息結構
    quint32 msgId = 0;                                                  // 伺服器統一遞增配發的訊息編號
    QString sender;                                                     // 發送者暱稱
    QString content;                                                    // 原始純文字內容（保留 Markdown / cpp 標記，接收端才轉 HTML）
    qint64 timestampMs = 0;                                             // 發送時間戳記（毫秒，自 Unix Epoch 起算）
    bool isBookmarked = false;                                          // 是否已被標記為重點書籤
};

struct FileMeta {                                                       // 共享檔案中繼資料（不含檔案本體位元組）
    quint32 fileId = 0;                                                 // 伺服器唯一遞增檔案編號（新版檔案會取得新的 fileId）
    QString fileName;                                                   // 原始純檔名（不含資料夾路徑，防止路徑遍歷）
    quint32 version = 1;                                                // 同名檔案自動遞增版號（1, 2, 3...）
    quint64 fileSize = 0;                                               // 檔案總位元組數
    QString uploader;                                                   // 上傳者暱稱
    QString note;                                                       // 上傳備註（例如「請確認紅圈位置」）
    bool isImage = false;                                               // 是否為圖片格式（決定點開時開啟內建繪圖視窗）
    qint64 timestampMs = 0;                                             // 檔案建立時間戳記（毫秒）
};

struct TodoItem {                                                       // 單筆群組待辦項目
    quint32 id = 0;                                                     // 伺服器遞增配發的待辦編號，防止多人同時新增撞號
    QString text;                                                       // 待辦事項文字內容
    QString creator;                                                    // 建立者暱稱
    QSet<QString> doneUsers;                                            // 已按下「完成」的成員暱稱集合（去重）
};

struct PomodoroState {                                                  // 伺服器端同步的番茄鐘完整狀態
    PomodoroPhase phase = PomodoroPhase::Focus;                         // 當前階段（預設專注）
    bool running = false;                                               // 是否正在倒數中
    bool demoFastMode = false;                                          // 是否啟用 10 秒快轉展示模式
    quint32 remainingSec = 25 * 60;                                     // 目前剩餘秒數（預設 25 分鐘）
    quint32 focusDurationSec = 25 * 60;                                 // 專注階段總秒數
    quint32 breakDurationSec = 5 * 60;                                  // 休息階段總秒數
    quint32 completedRounds = 0;                                        // 已完成的專注輪數累計
};

// ---------- QDataStream 統一設定 ----------
inline void initStream(QDataStream &stream)                             // inline 避免多個 .cpp 引入標頭檔時發生重複定義
{
    stream.setVersion(kStreamVersion);                                  // 固定 Qt 序列化格式版本
    stream.setByteOrder(QDataStream::BigEndian);                        // 統一採用網路標準大端序（Big-Endian）
}

// ---------- Struct 序列化運算子（重載 << 寫入、>> 讀出） ----------
inline QDataStream &operator<<(QDataStream &out, const UserInfo &u)     // 序列化 UserInfo 進串流
{
    return out << u.name << u.statusText << u.isTyping;                 // 依序寫入欄位（讀出順序必須完全相同）
}
inline QDataStream &operator>>(QDataStream &in, UserInfo &u)            // 從串流反序列化 UserInfo
{
    return in >> u.name >> u.statusText >> u.isTyping;                  // 依相同順序讀回欄位
}

inline QDataStream &operator<<(QDataStream &out, const ChatMessage &m)  // 序列化 ChatMessage
{
    return out << m.msgId << m.sender << m.content << m.timestampMs << m.isBookmarked; // 寫入訊息五個欄位
}
inline QDataStream &operator>>(QDataStream &in, ChatMessage &m)         // 反序列化 ChatMessage
{
    return in >> m.msgId >> m.sender >> m.content >> m.timestampMs >> m.isBookmarked; // 依序讀回五個欄位
}

inline QDataStream &operator<<(QDataStream &out, const FileMeta &f)     // 序列化 FileMeta
{
    return out << f.fileId << f.fileName << f.version << f.fileSize     // 寫入識別、檔名、版號與大小
               << f.uploader << f.note << f.isImage << f.timestampMs;   // 接著寫入上傳者、備註、是否為圖片與時間
}
inline QDataStream &operator>>(QDataStream &in, FileMeta &f)            // 反序列化 FileMeta
{
    return in >> f.fileId >> f.fileName >> f.version >> f.fileSize      // 讀回識別、檔名、版號與大小
           >> f.uploader >> f.note >> f.isImage >> f.timestampMs;    // 接著讀回上傳者、備註、是否為圖片與時間
}

inline QDataStream &operator<<(QDataStream &out, const TodoItem &t)     // 序列化 TodoItem
{
    return out << t.id << t.text << t.creator << t.doneUsers;           // Qt 原生支援 QSet<QString> 的直接序列化
}
inline QDataStream &operator>>(QDataStream &in, TodoItem &t)            // 反序列化 TodoItem
{
    return in >> t.id >> t.text >> t.creator >> t.doneUsers;            // 讀回待辦欄位與已完成集合
}

inline QDataStream &operator<<(QDataStream &out, const PomodoroState &s) // 序列化 PomodoroState
{
    return out << static_cast<quint8>(s.phase)                          // 列舉顯式轉為 1-Byte quint8 寫入
               << s.running                                             // 寫入倒數旗標
               << s.demoFastMode                                        // 寫入快轉旗標
               << s.remainingSec                                        // 寫入剩餘秒數
               << s.focusDurationSec                                    // 寫入專注秒數
               << s.breakDurationSec                                    // 寫入休息秒數
               << s.completedRounds;                                    // 寫入完成輪數
}
inline QDataStream &operator>>(QDataStream &in, PomodoroState &s)       // 反序列化 PomodoroState
{
    quint8 rawPhase = 0;                                                // 暫存讀出的原始數值
    in >> rawPhase                                                      // 讀回階段數值
        >> s.running                                                     // 讀回倒數旗標
        >> s.demoFastMode                                                // 讀回快轉旗標
        >> s.remainingSec                                                // 讀回剩餘秒數
        >> s.focusDurationSec                                            // 讀回專注秒數
        >> s.breakDurationSec                                            // 讀回休息秒數
        >> s.completedRounds;                                            // 讀回完成輪數
    s.phase = static_cast<PomodoroPhase>(rawPhase);                     // 轉回強型別列舉 PomodoroPhase
    return in;                                                          // 回傳串流供鏈式操作
}

// ---------- 封包打包與拆包（核心：解決 TCP 黏包與半包問題） ----------
inline QByteArray packPacket(PacketType type, const QByteArray &payload = {}) // 將型態與資料組成「4B 長度 + 1B 型態 + Payload」
{
    QByteArray frame;                                                   // 準備輸出封包緩衝區
    frame.reserve(static_cast<qsizetype>(kHeaderSize) + payload.size()); // 預先配置足夠空間，減少記憶體重配置次數

    QDataStream out(&frame, QIODevice::WriteOnly);                      // 以寫入模式把串流接到 frame 上
    initStream(out);                                                    // 套用統一的串流版本與 Big-Endian
    out << static_cast<quint32>(payload.size())                         // 寫入前 4 Bytes：Payload 實際長度（不含標頭 5B）
        << static_cast<quint8>(type);                                   // 寫入第 5 Byte：PacketType 封包型態代碼

    frame.append(payload);                                              // 直接附加原始位元組，避免 operator<<(QByteArray) 多塞 4B 長度
    return frame;                                                       // 回傳組裝完成的完整封包
}

inline ExtractResult tryExtractPacket(QByteArray &buffer,               // 嘗試從累積接收緩衝區中切出一筆完整封包
                                      PacketType &outType,              // 輸出：解析出的封包型態
                                      QByteArray &outPayload)           // 輸出：解析出的原始 Payload
{
    if (buffer.size() < static_cast<qsizetype>(kHeaderSize))            // 若連固定 5 Bytes 標頭都還沒收齊
        return ExtractResult::NeedMoreData;                             // 回傳「資料不足」，等下次收到更多 bytes 再試

    QDataStream in(buffer);                                             // 以唯讀模式讀取緩衝區開頭
    initStream(in);                                                     // 套用與打包完全一致的串流設定

    quint32 payloadSize = 0;                                            // 宣告變數存放標頭記錄的 Payload 長度
    quint8 rawType = 0;                                                 // 宣告變數存放標頭記錄的型態代碼
    in >> payloadSize >> rawType;                                       // 讀出前 5 Bytes 標頭

    if (in.status() != QDataStream::Ok || payloadSize > kMaxPayloadSize) // 檢查串流狀態與長度上限（防惡意或損壞封包）
        return ExtractResult::InvalidFrame;                             // 回傳無效封包，讓呼叫端中斷連線

    const quint64 totalSize = static_cast<quint64>(kHeaderSize) + payloadSize; // 用 quint64 計算整包總長，防止 32-bit 整數溢位
    if (static_cast<quint64>(buffer.size()) < totalSize)                // 若目前累積的 bytes 還不夠一整包（半包）
        return ExtractResult::NeedMoreData;                             // 暫不移除任何資料，繼續等待後續資料抵達

    outType = static_cast<PacketType>(rawType);                         // 輸出封包型態
    outPayload = buffer.mid(static_cast<qsizetype>(kHeaderSize),        // 跳過前 5 Bytes 標頭，截出精準長度的 Payload
                            static_cast<qsizetype>(payloadSize));
    buffer.remove(0, static_cast<qsizetype>(totalSize));                // 從接收緩衝區移除已處理的這一包（保留黏在後面的下一包）
    return ExtractResult::Ok;                                           // 回傳成功
}

// ---------- 檔案名稱與顯示格式共用工具 ----------
inline QString sanitizeFileName(const QString &pathOrName)              // 去除路徑成分，只留純檔名（防寫到指定資料夾之外）
{
    return QFileInfo(pathOrName).fileName();                            // 利用 QFileInfo 擷取最後一段檔名
}

inline bool isImageFileName(const QString &fileName)                    // 判斷檔名副檔名是否為可繪圖圖片格式
{
    const QString ext = QFileInfo(fileName).suffix().toLower();         // 取得小寫副檔名（不含小數點）
    return ext == QStringLiteral("png")                                 // 支援 PNG
           || ext == QStringLiteral("jpg")                                 // 支援 JPG
           || ext == QStringLiteral("jpeg")                                // 支援 JPEG
           || ext == QStringLiteral("bmp");                                // 支援 BMP
}

inline QString makeVersionedFileName(const QString &fileName, quint32 version) // 產生帶版號檔名（例如 note.txt -> note_v2.txt）
{
    const QFileInfo info(sanitizeFileName(fileName));                   // 先清理成純檔名再解析
    const QString base = info.completeBaseName();                       // 取得不含最後副檔名的主檔名（保留多點如 a.tar）
    const QString ext = info.suffix();                                  // 取得最後副檔名
    if (ext.isEmpty())                                                  // 若檔案沒有副檔名
        return QStringLiteral("%1_v%2").arg(base, QString::number(version)); // 直接接在尾端：name_v1
    return QStringLiteral("%1_v%2.%3").arg(base, QString::number(version), ext); // 有副檔名則插在中間：name_v1.ext
}

inline QString formatFileSize(quint64 bytes)                            // 將位元組數格式化成人類易讀的單位字串
{
    if (bytes < 1024ull)                                                // 小於 1 KB 直接顯示 B
        return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024ull * 1024ull)                                      // 小於 1 MB 顯示到小數點後一位的 KB
        return QStringLiteral("%1 KB").arg(QString::number(bytes / 1024.0, 'f', 1));
    return QStringLiteral("%1 MB").arg(QString::number(bytes / (1024.0 * 1024.0), 'f', 2)); // 1 MB 以上顯示兩位小數的 MB
}

} // namespace Protocol                                                 // 結束 Protocol 命名空間

#endif // PROTOCOL_H                                                    // 結束標頭檔保護
