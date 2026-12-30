#include "client_core.h"                                                // 引入對應標頭檔

#include <QAbstractSocket>                                              // 引入 Socket 狀態與錯誤列舉
#include <QDataStream>                                                  // 引入二進位序列化串流
#include <QDesktopServices>                                             // 引入呼叫系統預設程式開檔功能
#include <QDir>                                                         // 引入資料夾路徑與建立目錄類別
#include <QFileInfo>                                                    // 引入檔案存在性與大小查詢
#include <QIODevice>                                                    // 引入讀寫模式旗標
#include <QRegularExpression>                                           // 引入 Qt 正則表達式（排版與語法上色核心）
#include <QTcpSocket>                                                   // 引入 TCP Socket 類別
#include <QUrl>                                                         // 引入本機檔案 URI 轉換
#include <QUuid>                                                        // 引入 UUID 產生唯一的 tempId（配對上傳申請與回應）

namespace {                                                             // 匿名命名空間：內部常數不對外暴露
constexpr quint64 kMaxUploadBytes = 100ull * 1024ull * 1024ull;         // 單檔上傳大小上限 100 MB（與 Server 保持一致）
}                                                                       // 結束匿名命名空間

// =========================================================================
// MessageFormatter（輕量 Markdown 排版 ＋ C++ / Python 語法上色）
// =========================================================================
namespace MessageFormatter {

namespace {                                                             // 內部輔助命名空間（不需在 client_core.h 宣告）

const QRegularExpression &codeFenceRegex()                              // 單例回傳 ```lang ... ``` 程式碼區塊正則
{
    static const QRegularExpression re(                                 // static 只編譯一次正則，重複呼叫效能更好
        QStringLiteral(R"re(```([A-Za-z0-9_+#.-]*)[ \t]*\r?\n([\s\S]*?)```)re")); // 群組1抓語言名稱，群組2抓非貪婪程式碼內容
    return re;                                                          // 回傳常數參照
}

QString wrapCodeBlock(const QString &langLabel, const QString &innerHtml) // 包裝深色程式碼底框（相容 QTextBrowser）
{
    const QString escapedLabel = langLabel.toHtmlEscaped();             // 避免語言標籤含特殊字元破壞 HTML
    const QString headerHtml = escapedLabel.isEmpty()                   // 若有指定語言，在左上角顯示淡灰小標籤
                                   ? QString()
                                   : QStringLiteral(
                                         "<div style='color:#94a3b8;font-size:11px;margin-bottom:4px;'>%1</div>")
                                         .arg(escapedLabel);
    return QStringLiteral(                                              // 使用 table + pre 確保滿版深底與自動折行
               "<table width='100%' cellspacing='0' cellpadding='8' "
               "style='background-color:#1e1e1e;border:1px solid #3c3c3c;margin:4px 0;'>"
               "<tr><td>%1<pre style='margin:0;color:#d4d4d4;white-space:pre-wrap;"
               "font-family:Consolas,\"Courier New\",monospace;font-size:12px;'>%2</pre></td></tr>"
               "</table>")
        .arg(headerHtml, innerHtml);                                    // multi-arg 合併，避免 Clazy 警告
}

QString highlightPythonCode(const QString &rawCode)                     // Python 單趟語法上色（輸入為尚未 HTML 跳脫的原文）
{
    static const QRegularExpression re(QStringLiteral(
        R"regex((?<comment>#[^\n]*)|(?<string>(?<![A-Za-z0-9_])[rRbBuUfF]{0,2}(?:"""(?:\\[\s\S]\vert{}[^\\])*?"""|'''(?:\\[\s\S]\vert{}[^\\])*?'''|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'))|(?<decorator>@[A-Za-z_][A-Za-z0-9_.]*)|(?<keyword>\b(?:False|None|True|and|as|assert|async|await|break|class|continue|def|del|elif|else|except|finally|for|from|global|if|import|in|is|lambda|nonlocal|not|or|pass|raise|return|try|while|with|yield|match|case)\b)|(?<builtin>\b(?:print|len|range|int|float|str|bool|list|dict|set|tuple|input|open|sum|min|max|abs|round|sorted|enumerate|zip|map|filter|type|isinstance|super|self|cls)\b)|(?<number>\b(?:0[xX][0-9a-fA-F_]+|0[bB][01_]+|0[oO][0-7_]+|\d[\d_]*(?:\.[\d_]+)?(?:[eE][+-]?[\d_]+)?)\b))regex"));

    QString result;                                                     // 累積上色後的 HTML 內文
    result.reserve(rawCode.size() * 2);                                 // 預配空間減少字串重配置
    qsizetype lastPos = 0;                                              // 記錄上一段未上色文字起點

    QRegularExpressionMatchIterator it = re.globalMatch(rawCode);       // 單趟掃描，避免註解與字串內的關鍵字被誤染
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        const qsizetype start = m.capturedStart();                      // 本次命中 token 起點
        const qsizetype len = m.capturedLength();                       // 本次命中 token 長度

        result += rawCode.mid(lastPos, start - lastPos).toHtmlEscaped(); // 前方一般文字先做 HTML 跳脫

        const QString token = m.captured(0).toHtmlEscaped();            // token 本身同樣先跳脫 HTML
        QString color;                                                  // 依命中群組決定顏色
        if (m.capturedStart(QStringLiteral("comment")) >= 0) {
            color = QStringLiteral("#6a9955");                          // # 單行註解：綠色
        } else if (m.capturedStart(QStringLiteral("string")) >= 0) {
            color = QStringLiteral("#ce9178");                          // 字串（含 f/r/三引號）：橘棕色
        } else if (m.capturedStart(QStringLiteral("decorator")) >= 0) {
            color = QStringLiteral("#c586c0");                          // @裝飾器：紫色
        } else if (m.capturedStart(QStringLiteral("keyword")) >= 0) {
            color = QStringLiteral("#569cd6");                          // 關鍵字：藍色
        } else if (m.capturedStart(QStringLiteral("builtin")) >= 0) {
            color = QStringLiteral("#dcdcaa");                          // 內建函式／self：淡黃色
        } else if (m.capturedStart(QStringLiteral("number")) >= 0) {
            color = QStringLiteral("#b5cea8");                          // 數字（含進位與浮點）：淺綠色
        }

        if (!color.isEmpty())                                           // 包上對應顏色的 <span>
            result += QStringLiteral("<span style='color:%1;'>%2</span>").arg(color, token);
        else
            result += token;

        lastPos = start + len;                                          // 游標推至目前 token 結尾
    }

    result += rawCode.mid(lastPos).toHtmlEscaped();                     // 補上最後一段剩餘程式碼
    return wrapCodeBlock(QStringLiteral("python"), result);             // 套上深色底框並標記 python
}

} // namespace                                                          // 結束內部輔助命名空間

QString highlightCppCode(const QString &code)                           // 將 C++ 程式碼上色成 HTML 深色區塊
{
    static const QRegularExpression tokenRe(                            // 合併成單一正則，避免重複替換時 HTML 標籤互相干擾
        QStringLiteral(R"re((//[^\n]*|/\*[\s\S]*?\*/))re")              // 群組 1：單行 // 或多行 /* ... */ 註解
            + QStringLiteral(R"re(|("(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'))re") // 群組 2：雙引號字串或單引號字元（含跳脫字元）
            + QStringLiteral(R"re(|(^[ \t]*#[ \t]*[A-Za-z_]\w*))re")    // 群組 3：行首 #include 等前置處理指令
            + QStringLiteral(R"re(|(\b(?:alignas|auto|bool|break|case|catch|char|class|const|constexpr|continue|default|delete|do|double|else|enum|explicit|extern|false|float|for|friend|if|inline|int|long|mutable|namespace|new|noexcept|nullptr|operator|override|private|protected|public|qint64|quint8|quint16|quint32|quint64|return|short|signed|sizeof|static|static_cast|struct|switch|template|this|throw|true|try|typedef|typename|unsigned|using|virtual|void|while|QByteArray|QDataStream|QImage|QList|QMap|QPainter|QSet|QString|QTcpServer|QTcpSocket|QTimer|QVector|QWidget)\b))re") // 群組 4：C++ 與常見 Qt 型別關鍵字
            + QStringLiteral(R"re(|(\b(?:0[xX][0-9A-Fa-f]+|\d+(?:\.\d+)?)\b))re"), // 群組 5：十六進位整數或一般整數/浮點數
        QRegularExpression::MultilineOption);                           // 啟用多行模式，讓 ^ 能匹配每一行行首

    QString out;                                                        // 存放上色後的 HTML 內容
    out.reserve(code.size() * 2);                                       // 預先配置容量，減少字串反覆搬移

    qsizetype lastPos = 0;                                              // 記錄上一個比對結束位置
    QRegularExpressionMatchIterator it = tokenRe.globalMatch(code);     // 全文由左至右掃描所有 Token
    while (it.hasNext()) {                                              // 只要還有下一個比對結果
        const QRegularExpressionMatch m = it.next();                    // 取得當前匹配
        out += code.mid(lastPos, m.capturedStart() - lastPos).toHtmlEscaped(); // 先把前面未匹配的符號/變數做 HTML 跳脫

        const QString token = m.captured(0).toHtmlEscaped();            // 將當前匹配文字也跳脫（避免 <iostream> 變標籤）
        QString color;                                                  // 依匹配群組決定 VS Code 深色主題配色
        if (m.capturedStart(1) != -1) {                                 // 命中群組 1（註解）
            color = QStringLiteral("#6a9955");                          // 綠色
        } else if (m.capturedStart(2) != -1) {                          // 命中群組 2（字串／字元）
            color = QStringLiteral("#ce9178");                          // 橘棕色
        } else if (m.capturedStart(3) != -1) {                          // 命中群組 3（前置處理）
            color = QStringLiteral("#c586c0");                          // 紫色
        } else if (m.capturedStart(4) != -1) {                          // 命中群組 4（關鍵字／Qt 型別）
            color = QStringLiteral("#569cd6");                          // 藍色
        } else {                                                        // 命中群組 5（數值）
            color = QStringLiteral("#b5cea8");                          // 淺綠色
        }

        out += QStringLiteral("<span style='color:%1;'>%2</span>").arg(color, token); // 包上指定顏色的 span 標籤
        lastPos = m.capturedEnd();                                      // 推進掃描游標
    }
    out += code.mid(lastPos).toHtmlEscaped();                           // 補上最後一段未匹配的程式碼並跳脫

    return wrapCodeBlock(QStringLiteral("cpp"), out);                   // 與 Python 共用同一個深色程式碼底框
}

QString formatInlineMarkdown(const QString &text)                       // 處理一般文字段落的行內 Markdown 標記
{
    QString html = text.toHtmlEscaped();                                // 關鍵安全步驟：先跳脫 < > & 防止使用者文字破版或注入標籤

    // 處理順序不可顛倒：***粗斜體*** -> **粗體** -> *斜體* -> ==螢光底==
    static const QRegularExpression boldItalicRe(QStringLiteral(R"re(\*\*\*(.+?)\*\*\*)re")); // 匹配 ***內容***（非貪婪）
    html.replace(boldItalicRe, QStringLiteral("<b><i>\\1</i></b>"));   // 轉為粗斜體標籤

    static const QRegularExpression boldRe(QStringLiteral(R"re(\*\*(.+?)\*\*)re")); // 匹配 **內容**（非貪婪）
    html.replace(boldRe, QStringLiteral("<b>\\1</b>"));                 // 轉為粗體標籤

    // 前後斷言排除「**」與空白，避免數學式「2 * 3 * 4」的乘號被誤判為斜體
    static const QRegularExpression italicRe(
        QStringLiteral(R"re((?<!\*)\*(?!\s)([^*\n]+?)(?<!\s)\*(?!\*))re"));
    html.replace(italicRe, QStringLiteral("<i>\\1</i>"));               // 轉為斜體標籤

    static const QRegularExpression markRe(QStringLiteral(R"re(==(.+?)==)re")); // 匹配 ==內容==（非貪婪）
    html.replace(
        markRe,
        QStringLiteral("<span style='background-color:#fff3a0; color:#000000;'>\\1</span>")); // 轉為黃底黑字螢光標記

    html.replace(QLatin1Char('\n'), QStringLiteral("<br>"));            // 將純文字換行符轉成 HTML <br> 標籤
    return html;                                                        // 回傳安全排版 HTML
}

QString toHtml(const QString &rawText)                                  // 整合轉換入口：先切程式碼區塊，再轉行內排版
{
    QString normalized = rawText;                                       // 複製一份輸入文字以統一換行格式
    normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));   // 將 Windows CRLF 統一轉成 LF 方便正則處理

    QString result;                                                     // 最終輸出 HTML 字串
    result.reserve(normalized.size() * 2);                              // 預配空間

    const QRegularExpression &fenceRe = codeFenceRegex();               // 取得 ``` 區塊正則
    qsizetype lastPos = 0;                                              // 記錄一般文字段落起點
    QRegularExpressionMatchIterator it = fenceRe.globalMatch(normalized); // 依序找出所有程式碼區塊

    while (it.hasNext()) {                                              // 逐一處理「一般段 -> 程式碼段」
        const QRegularExpressionMatch m = it.next();                    // 取得一個 ``` 區塊
        QString before = normalized.mid(lastPos, m.capturedStart() - lastPos); // 截出區塊前面的一般文字
        if (lastPos > 0 && before.startsWith(QLatin1Char('\n')))        // 吃掉緊跟在前一個 ``` 後面的多餘空行
            before.remove(0, 1);
        if (!before.isEmpty())                                          // 若有一般文字則交給行內排版函式處理
            result += formatInlineMarkdown(before);

        const QString lang = m.captured(1).trimmed().toLower();         // 取出語言標籤（群組 1）並統一小寫
        QString codeBody = m.captured(2);                               // 取出程式碼區塊內容（群組 2）
        if (codeBody.endsWith(QLatin1Char('\n')))                       // 去掉結束 ``` 前最後一個換行，避免框底多一空行
            codeBody.chop(1);

        if (lang == QStringLiteral("python") || lang == QStringLiteral("py")) { // Python 語言標籤
            result += highlightPythonCode(codeBody);                    // 交給 Python 語法上色函式
        } else if (lang == QStringLiteral("cpp") || lang == QStringLiteral("c++")
                   || lang == QStringLiteral("cc") || lang == QStringLiteral("c")
                   || lang == QStringLiteral("h") || lang == QStringLiteral("hpp")) { // C / C++ 語言標籤
            result += highlightCppCode(codeBody);                       // 交給 C++ 語法上色函式
        } else {                                                        // 其他語言或未指定標籤
            result += wrapCodeBlock(lang, codeBody.toHtmlEscaped());    // 以純文字深色框顯示（不亂套 C++ 規則）
        }

        lastPos = m.capturedEnd();                                      // 游標移至目前 ``` 結尾之後
    }

    QString tail = normalized.mid(lastPos);                             // 處理最後一個程式碼區塊後方的剩餘文字
    if (lastPos > 0 && tail.startsWith(QLatin1Char('\n')))              // 吃掉多餘前導換行
        tail.remove(0, 1);
    if (!tail.isEmpty())                                                // 若有剩餘文字則套用行內排版
        result += formatInlineMarkdown(tail);

    return result;                                                      // 回傳完整渲染用 HTML
}

bool isImportantMessage(const Protocol::ChatMessage &msg)               // 判斷訊息是否符合「只看重點」篩選條件
{
    if (msg.isBookmarked)                                               // 有被標記為重點書籤的訊息一定保留
        return true;

    QString textOnly = msg.content;                                     // 複製訊息內容
    textOnly.remove(codeFenceRegex());                                  // 先移除程式碼區塊，避免 ** / == 被誤判成重點

    static const QRegularExpression keyRe(QStringLiteral(R"re(\*\*(.+?)\*\*|==(.+?)==)re")); // 檢查是否有 **粗體** 或 ==螢光==
    return keyRe.match(textOnly).hasMatch();                            // 命中任一種重點標記即回傳 true
}

} // namespace MessageFormatter                                         // 結束 MessageFormatter 命名空間

// =========================================================================
// FileTransfer（獨立接收資料夾、64 KB 分塊傳檔、點開觸發已讀）
// =========================================================================
FileTransfer::FileTransfer(QObject *parent)                             // FileTransfer 建構函式
    : QObject(parent)                                                   // 初始化 QObject 基底
{
}

FileTransfer::~FileTransfer()                                           // FileTransfer 解構函式
{
    reset();                                                            // 釋放時安全關閉所有開啟中的接收檔案
}

QString FileTransfer::sanitizeDirSuffix(const QString &name)            // 將暱稱整理成安全的資料夾名稱後綴
{
    QString safe = name;                                                // 複製原始暱稱
    static const QRegularExpression badChars(QStringLiteral(R"re([<>:"/\\|?*\s]+)re")); // 匹配 Windows 禁用的路徑字元與空白
    safe.replace(badChars, QStringLiteral("_"));                        // 一律替換成底線
    if (safe.isEmpty())                                                 // 若清理後變成空字串則使用預設名
        safe = QStringLiteral("client");
    return safe;                                                        // 回傳安全後綴
}

void FileTransfer::setUserName(const QString &userName)                 // 設定當前客戶端暱稱並建立專屬接收目錄
{
    const QString folderName = QStringLiteral("downloads_%1").arg(sanitizeDirSuffix(userName)); // 例如 downloads_A
    m_downloadDir = QDir::current().filePath(folderName);               // 置於程式執行目錄底下（單機多開互不干擾）
    QDir().mkpath(m_downloadDir);                                       // 若資料夾不存在則自動建立
}

void FileTransfer::reset()                                              // 重設全部傳輸狀態與快取
{
    for (auto &incoming : m_incoming) {                                 // 關閉所有接收一半的檔案控制代碼
        if (incoming.file && incoming.file->isOpen())
            incoming.file->close();
    }
    m_incoming.clear();                                                 // 清空下載中表
    m_pendingUploads.clear();                                           // 清空等待上傳表
    m_metas.clear();                                                    // 清空檔案資訊快取
    m_localPaths.clear();                                               // 清空本地路徑快取
}

void FileTransfer::startUpload(const QString &localPath,                // 啟動檔案上傳流程（第一步：向伺服器申請）
                               const QString &note,
                               const QString &overrideFileName)
{
    const QFileInfo info(localPath);                                    // 檢查本地檔案狀態
    if (!info.exists() || !info.isFile()) {                             // 若檔案不存在或選到資料夾則阻擋
        emit transferError(QStringLiteral("找不到要上傳的檔案：%1").arg(localPath));
        return;
    }

    const quint64 fileSize = static_cast<quint64>(info.size());         // 取得檔案總位元組數
    if (fileSize == 0) {                                                // 阻擋 0 Byte 空檔避免分塊數為 0
        emit transferError(QStringLiteral("檔案大小為 0 Bytes，無法上傳。"));
        return;
    }
    if (fileSize > kMaxUploadBytes) {                                   // 阻擋超過 100 MB 的過大檔案
        emit transferError(QStringLiteral("檔案超過 100 MB 上限。"));
        return;
    }

    const QString logicalName = overrideFileName.trimmed().isEmpty()    // 若無指定邏輯檔名就用原檔名
                                    ? Protocol::sanitizeFileName(localPath)
                                    : Protocol::sanitizeFileName(overrideFileName); // 標註圖回傳時沿用原名以利升版 v2
    const QString tempId = QUuid::createUuid().toString(QUuid::WithoutBraces); // 產生唯一配對編號

    PendingUpload pending;                                              // 暫存此筆上傳等待核准回應
    pending.localPath = localPath;
    pending.logicalFileName = logicalName;
    pending.note = note.trimmed();
    pending.fileSize = fileSize;
    m_pendingUploads.insert(tempId, pending);                           // 存入等待表

    QByteArray payload;                                                 // 組裝 FileUploadStartReq 封包內容
    QDataStream out(&payload, QIODevice::WriteOnly);
    Protocol::initStream(out);
    out << tempId << logicalName << fileSize << pending.note;           // 依協定順序寫入欄位
    emit packetReady(Protocol::PacketType::FileUploadStartReq, payload); // 交由 ClientController 送出
}

void FileTransfer::handleUploadStartResp(const QString &tempId,         // 收到伺服器上傳核准回應後切塊送出
                                         quint32 fileId,
                                         quint32 version,
                                         bool ok,
                                         const QString &reason)
{
    Q_UNUSED(version);                                                  // 版號會隨 FileMetaBroadcast 統一回傳更新
    if (!m_pendingUploads.contains(tempId))                             // 忽略找不到配對的回應
        return;

    const PendingUpload pending = m_pendingUploads.take(tempId);        // 取出並移除該等待任務
    if (!ok) {                                                          // 若伺服器拒絕上傳則提示錯誤並結束
        emit transferError(reason.isEmpty() ? QStringLiteral("伺服器拒絕上傳檔案。") : reason);
        return;
    }

    QFile file(pending.localPath);                                      // 開啟本地原檔準備讀取
    if (!file.open(QIODevice::ReadOnly)) {
        emit transferError(QStringLiteral("無法讀取本地檔案：%1").arg(pending.localPath));
        return;
    }

    m_localPaths.insert(fileId, pending.localPath);                     // 直接記錄原檔路徑（上傳者自己也能直接點開預覽）

    const quint32 totalChunks = static_cast<quint32>(                   // 無條件進位計算總共要切幾塊 64 KB
        (pending.fileSize + Protocol::kFileChunkSize - 1) / Protocol::kFileChunkSize);

    quint64 sentBytes = 0;                                              // 累計已送出位元組數（算進度百分比用）
    for (quint32 idx = 0; idx < totalChunks; ++idx) {                   // 逐塊讀取並送出 FileChunk 封包
        const QByteArray chunk = file.read(Protocol::kFileChunkSize);   // 最多讀 64 KB
        if (chunk.isEmpty() && !file.atEnd()) {                         // 若未到檔尾卻讀出空資料代表讀取異常
            emit transferError(QStringLiteral("讀取檔案分塊失敗：%1").arg(pending.logicalFileName));
            return;
        }

        QByteArray payload;                                             // 組裝單塊封包
        QDataStream out(&payload, QIODevice::WriteOnly);
        Protocol::initStream(out);
        out << fileId << idx << totalChunks << chunk;                   // 寫入檔案ID、分塊索引、總分塊數與資料
        emit packetReady(Protocol::PacketType::FileChunk, payload);     // 發出封包送往伺服器

        sentBytes += static_cast<quint64>(chunk.size());                // 累加進度
        emit uploadProgress(fileId, sentBytes, pending.fileSize);       // 通知介面更新上傳百分比
    }
    file.close();                                                       // 全部送完後關閉本地原檔
}

void FileTransfer::handleFileMeta(const Protocol::FileMeta &meta)       // 登錄檔案中繼資料
{
    m_metas.insert(meta.fileId, meta);                                  // 存入 fileId -> FileMeta 快取
    if (hasLocalFile(meta.fileId))                                      // 若本機已有原檔（上傳者本人）直接通知備妥
        emit fileReady(meta.fileId, m_localPaths.value(meta.fileId));
}

void FileTransfer::handleFileChunk(quint32 fileId,                      // 處理接收到的單塊檔案資料
                                   quint32 chunkIndex,
                                   quint32 totalChunks,
                                   const QByteArray &data)
{
    if (totalChunks == 0 || chunkIndex >= totalChunks)                  // 防呆：檢查分塊編號合法性
        return;
    if (hasLocalFile(fileId) || !m_metas.contains(fileId))              // 本機已有檔或未知中繼資料時略過
        return;

    auto it = m_incoming.find(fileId);                                  // 檢查是否已經建立過本地寫入檔
    if (it == m_incoming.end()) {                                       // 第一塊抵達時初始化本地檔案
        if (m_downloadDir.isEmpty())                                    // 若尚未設定目錄則退回預設資料夾
            setUserName(QStringLiteral("client"));
        QDir().mkpath(m_downloadDir);                                   // 確保目錄存在

        const Protocol::FileMeta &meta = m_metas[fileId];               // 取出該檔案中繼資料
        const QString saveName = Protocol::makeVersionedFileName(meta.fileName, meta.version); // 加上 _vX 避免覆蓋舊版
        const QString savePath = QDir(m_downloadDir).filePath(saveName); // 組成專屬資料夾下的完整路徑

        auto file = std::make_shared<QFile>(savePath);                  // 建立寫入檔案物件
        if (!file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {  // 開啟寫入並清空同名殘檔
            emit transferError(QStringLiteral("無法建立接收檔案：%1").arg(savePath));
            return;
        }

        IncomingTransfer incoming;                                      // 填入接收中紀錄
        incoming.savePath = savePath;
        incoming.file = file;
        incoming.totalChunks = totalChunks;
        it = m_incoming.insert(fileId, incoming);                       // 登錄至進行中接收表
    }

    IncomingTransfer &incoming = it.value();                            // 取得當前接收任務參照
    const qint64 offset =                                               // 依分塊序號計算寫入偏移位置
        static_cast<qint64>(chunkIndex) * static_cast<qint64>(Protocol::kFileChunkSize);
    if (!incoming.file->seek(offset) || incoming.file->write(data) != data.size()) { // 定位並確認完整寫入
        emit transferError(QStringLiteral("寫入接收檔案分塊失敗。"));
        incoming.file->close();
        m_incoming.erase(it);                                           // 失敗則放棄並清掉任務
        return;
    }

    incoming.receivedChunks.insert(chunkIndex);                         // 記錄已收到的分塊編號
    emit downloadProgress(fileId,                                       // 通知介面更新下載百分比
                          static_cast<quint32>(incoming.receivedChunks.size()),
                          incoming.totalChunks);

    if (static_cast<quint32>(incoming.receivedChunks.size()) == incoming.totalChunks) { // 若已收齊所有分塊
        incoming.file->flush();                                         // 強制刷新緩衝寫入硬碟
        incoming.file->close();                                         // 關閉檔案控制代碼
        const QString savedPath = incoming.savePath;                    // 保留已存路徑字串
        m_incoming.erase(it);                                           // 移除已完成接收任務

        m_localPaths.insert(fileId, savedPath);                         // 登記至本地可用檔案表
        emit fileReady(fileId, savedPath);                              // 通知控制器檔案已備妥（仍未回報已讀！）
    }
}

bool FileTransfer::hasLocalFile(quint32 fileId) const                   // 檢查本機是否真有這份檔案
{
    if (!m_localPaths.contains(fileId))                                 // 路徑表中沒有紀錄
        return false;
    return QFileInfo::exists(m_localPaths.value(fileId));               // 再確認硬碟上沒被手動刪掉
}

void FileTransfer::requestOpenFile(quint32 fileId)                      // 處理使用者點擊檔案卡片的「開啟」動作
{
    if (!m_metas.contains(fileId)) {                                    // 找不到中繼資料則警告
        emit transferError(QStringLiteral("找不到該檔案資訊。"));
        return;
    }

    if (!hasLocalFile(fileId)) {                                        // 若本機還沒有檔案（例如晚加入者）
        emit downloadNeeded(fileId);                                    // 先發出補抓信號，收齊後會自動再開
        return;
    }

    const Protocol::FileMeta &meta = m_metas[fileId];                   // 取得檔案資訊
    const QString path = m_localPaths.value(fileId);                    // 取得本機路徑

    if (meta.isImage) {                                                 // 若為支援的圖片格式
        emit openImageRequested(meta, path);                            // 要求 UI 開啟雙圖層看圖＋繪圖視窗
        emit fileOpened(fileId);                                        // 確定點開圖片後，才觸發回報已讀
        return;
    }

    if (QDesktopServices::openUrl(QUrl::fromLocalFile(path))) {         // 一般檔案則呼叫作業系統預設程式開啟
        emit fileOpened(fileId);                                        // 系統成功開啟後才觸發回報已讀
    } else {
        emit transferError(QStringLiteral("無法使用系統程式開啟檔案：%1").arg(path));
    }
}

// =========================================================================
// ClientController（TCP 連線、封包收發轉接、狀態快取）
// =========================================================================
ClientController::ClientController(QObject *parent)                     // ClientController 建構函式
    : QObject(parent)
    , m_socket(new QTcpSocket(this))                                    // 建立 TCP Socket
    , m_fileTransfer(new FileTransfer(this))                            // 建立檔案傳輸模組
{
    connect(m_socket, &QTcpSocket::connected,                           // 連線成功時自動送 JoinReq
            this, &ClientController::onSocketConnected);
    connect(m_socket, &QTcpSocket::disconnected,                        // 斷線時重設狀態
            this, &ClientController::onSocketDisconnected);
    connect(m_socket, &QTcpSocket::readyRead,                           // 有資料抵達時拆包
            this, &ClientController::onSocketReadyRead);
    connect(m_socket, &QTcpSocket::errorOccurred,                       // 連線異常時通知 UI
            this, &ClientController::onSocketError);

    connect(m_fileTransfer, &FileTransfer::packetReady,                 // 傳檔模組產出的封包統一經由此處送出
            this, &ClientController::sendPacket);
    connect(m_fileTransfer, &FileTransfer::fileReady,                   // 檔案存完後檢查是否有排隊待開
            this, &ClientController::onFileReady);
    connect(m_fileTransfer, &FileTransfer::openImageRequested,          // 轉發開啟圖片繪圖視窗信號給 UI
            this, &ClientController::openImageRequested);
    connect(m_fileTransfer, &FileTransfer::transferError,               // 轉發檔案錯誤給 UI 彈出警告
            this, &ClientController::fileError);
    connect(m_fileTransfer, &FileTransfer::fileOpened, this, [this](quint32 fileId) { // 確定點開檔案後才回報已讀
        QByteArray payload;
        QDataStream out(&payload, QIODevice::WriteOnly);
        Protocol::initStream(out);
        out << fileId;
        sendPacket(Protocol::PacketType::FileOpenAckReq, payload);      // 送出 FileOpenAckReq 通知伺服器更新已讀名單
    });
    connect(m_fileTransfer, &FileTransfer::downloadNeeded, this, [this](quint32 fileId) { // 本機缺檔時送出補抓請求
        m_pendingOpenAfterDownload.insert(fileId);                      // 登記為下載完要立刻開啟
        QByteArray payload;
        QDataStream out(&payload, QIODevice::WriteOnly);
        Protocol::initStream(out);
        out << fileId;
        sendPacket(Protocol::PacketType::FileDownloadReq, payload);     // 送出 FileDownloadReq 向伺服器索取分塊
    });
    connect(m_fileTransfer, &FileTransfer::uploadProgress,              // 換算上傳百分比給 UI 顯示
            this, [this](quint32 fileId, quint64 sent, quint64 total) {
                if (total > 0)
                    emit fileTransferProgress(fileId, static_cast<int>(sent * 100 / total), true);
            });
    connect(m_fileTransfer, &FileTransfer::downloadProgress,            // 換算下載百分比給 UI 顯示
            this, [this](quint32 fileId, quint32 recv, quint32 total) {
                if (total > 0)
                    emit fileTransferProgress(fileId, static_cast<int>(recv * 100 / total), false);
            });
}

void ClientController::connectToServer(const QString &host, quint16 port, const QString &userName) // 發起連線與登入
{
    const QString trimmedName = userName.trimmed();                     // 去除暱稱前後空白
    if (trimmedName.isEmpty()) {                                        // 擋下空白暱稱避免白連一次
        emit joinRejected(QStringLiteral("暱稱不可為空白。"));
        return;
    }

    if (m_socket->state() != QAbstractSocket::UnconnectedState)         // 若前次連線尚未完全關閉則先強制重置
        m_socket->abort();

    m_recvBuffer.clear();                                               // 清空舊接收緩衝
    m_joined = false;                                                   // 重設加入狀態
    m_userName.clear();
    m_pendingUserName = trimmedName;                                    // 暫存暱稱，等 connected 信號觸發時送出
    m_fileTransfer->reset();                                            // 清空舊連線的檔案快取
    m_fileMetas.clear();
    m_fileTargets.clear();
    m_fileOpened.clear();
    m_pendingOpenAfterDownload.clear();

    m_socket->connectToHost(host.trimmed().isEmpty() ? QStringLiteral("127.0.0.1") : host.trimmed(), // 空 IP 預設連本機
                            port);                                      // 連線至指定通訊埠
}

void ClientController::disconnectFromServer()                           // 主動斷線
{
    m_joined = false;                                                   // 先標記為未加入
    m_pendingUserName.clear();
    if (m_socket->state() != QAbstractSocket::UnconnectedState)
        m_socket->disconnectFromHost();                                 // 禮貌性關閉 TCP 連線
}

void ClientController::sendChat(const QString &content)                 // 送出聊天訊息
{
    if (!m_joined || content.trimmed().isEmpty())                       // 未加入或全空白則忽略
        return;
    QByteArray payload;
    QDataStream out(&payload, QIODevice::WriteOnly);
    Protocol::initStream(out);
    out << content;                                                     // 保留原文排版標記送出
    sendPacket(Protocol::PacketType::ChatSendReq, payload);
}

void ClientController::sendStatus(const QString &statusText)            // 更新個人自訂狀態
{
    if (!m_joined)
        return;
    QByteArray payload;
    QDataStream out(&payload, QIODevice::WriteOnly);
    Protocol::initStream(out);
    out << statusText.trimmed();                                        // 去除前後空白後送出
    sendPacket(Protocol::PacketType::StatusUpdateReq, payload);
}

void ClientController::sendTyping(bool isTyping)                        // 回報正在輸入狀態
{
    if (!m_joined)
        return;
    QByteArray payload;
    QDataStream out(&payload, QIODevice::WriteOnly);
    Protocol::initStream(out);
    out << isTyping;
    sendPacket(Protocol::PacketType::TypingReq, payload);
}

void ClientController::toggleBookmark(quint32 msgId, bool bookmarked)   // 切換訊息重點書籤
{
    if (!m_joined)
        return;
    QByteArray payload;
    QDataStream out(&payload, QIODevice::WriteOnly);
    Protocol::initStream(out);
    out << msgId << bookmarked;
    sendPacket(Protocol::PacketType::BookmarkToggle, payload);
}

void ClientController::uploadFile(const QString &localPath,             // 啟動檔案上傳（供主視窗與繪圖視窗呼叫）
                                  const QString &note,
                                  const QString &overrideFileName)
{
    if (!m_joined) {
        emit fileError(QStringLiteral("尚未連線至伺服器。"));
        return;
    }
    m_fileTransfer->startUpload(localPath, note, overrideFileName);
}

void ClientController::openFile(quint32 fileId)                         // 點擊開啟檔案卡片
{
    if (!m_joined)
        return;
    m_fileTransfer->requestOpenFile(fileId);
}

void ClientController::remindUnreadFile(quint32 fileId)                 // 發送未讀檔案提醒
{
    if (!m_joined)
        return;
    QByteArray payload;
    QDataStream out(&payload, QIODevice::WriteOnly);
    Protocol::initStream(out);
    out << fileId;
    sendPacket(Protocol::PacketType::FileRemindReq, payload);
}

void ClientController::addTodo(const QString &text)                     // 新增群組待辦
{
    if (!m_joined || text.trimmed().isEmpty())
        return;
    QByteArray payload;
    QDataStream out(&payload, QIODevice::WriteOnly);
    Protocol::initStream(out);
    out << text.trimmed();
    sendPacket(Protocol::PacketType::TodoAddReq, payload);
}

void ClientController::toggleTodo(quint32 todoId, bool done)            // 切換待辦完成狀態
{
    if (!m_joined)
        return;
    QByteArray payload;
    QDataStream out(&payload, QIODevice::WriteOnly);
    Protocol::initStream(out);
    out << todoId << done;
    sendPacket(Protocol::PacketType::TodoToggleReq, payload);
}

void ClientController::controlPomodoro(Protocol::PomodoroAction action) // 控制同步番茄鐘
{
    if (!m_joined)
        return;
    QByteArray payload;
    QDataStream out(&payload, QIODevice::WriteOnly);
    Protocol::initStream(out);
    out << static_cast<quint8>(action) << quint32(0) << quint32(0);     // 後兩欄填 0 表示沿用伺服器預設秒數
    sendPacket(Protocol::PacketType::PomodoroControlReq, payload);
}

void ClientController::onSocketConnected()                              // TCP 建立連線後自動送出申請加入封包
{
    QByteArray payload;
    QDataStream out(&payload, QIODevice::WriteOnly);
    Protocol::initStream(out);
    out << m_pendingUserName;                                           // 攜帶申請暱稱
    sendPacket(Protocol::PacketType::JoinReq, payload);
}

void ClientController::onSocketDisconnected()                           // 斷線時重設緩衝區並通知 UI
{
    m_joined = false;
    m_recvBuffer.clear();
    m_pendingOpenAfterDownload.clear();
    emit disconnected();
}

void ClientController::onSocketReadyRead()                              // 接收資料並用 while 完整拆解所有封包
{
    m_recvBuffer.append(m_socket->readAll());                           // 將本次收到的 TCP 資料附加至緩衝尾端

    while (m_socket->state() == QAbstractSocket::ConnectedState) {      // 持續拆包直到遇到半包或斷線
        Protocol::PacketType type{};
        QByteArray payload;
        const Protocol::ExtractResult res =
            Protocol::tryExtractPacket(m_recvBuffer, type, payload);    // 依 4B 長度 + 1B 型態切包

        if (res == Protocol::ExtractResult::NeedMoreData)               // 半包：等待下次 readyRead 補齊
            break;
        if (res == Protocol::ExtractResult::InvalidFrame) {             // 損壞封包：主動斷線
            emit connectionError(QStringLiteral("收到損壞封包，已中斷連線。"));
            m_socket->disconnectFromHost();
            break;
        }
        handlePacket(type, payload);                                    // 交給分流函式處理
    }
}

void ClientController::onSocketError()                                  // 處理底層 Socket 錯誤
{
    if (m_socket->error() == QAbstractSocket::RemoteHostClosedError && !m_joined) // 被伺服器拒絕加入時會主動斷線，不重複報錯
        return;
    emit connectionError(m_socket->errorString());                      // 將 Qt 錯誤說明轉發給 UI 顯示
}

void ClientController::onFileReady(quint32 fileId, const QString &localPath) // 下載補抓完成時的回呼
{
    Q_UNUSED(localPath);
    if (m_pendingOpenAfterDownload.remove(fileId))                      // 若使用者剛剛點過開啟但本地缺檔
        m_fileTransfer->requestOpenFile(fileId);                        // 下載好立刻自動開啟並觸發已讀回報
}

void ClientController::sendPacket(Protocol::PacketType type, const QByteArray &payload) // 統一送包出口
{
    if (m_socket->state() != QAbstractSocket::ConnectedState)           // 確認連線存活
        return;
    m_socket->write(Protocol::packPacket(type, payload));               // 封裝標頭後寫入 Socket
}

void ClientController::handlePacket(Protocol::PacketType type, const QByteArray &payload) // 處理來自伺服器的各類封包
{
    QDataStream in(payload);                                            // 建立唯讀反序列化串流
    Protocol::initStream(in);                                           // 套用統一版號與 Big-Endian

    switch (type) {
    case Protocol::PacketType::JoinResp: {                              // 加入審核結果
        bool accepted = false;
        QString reason;
        QString assignedName;
        in >> accepted >> reason >> assignedName;
        if (in.status() != QDataStream::Ok)
            return;
        if (!accepted) {                                                // 若被拒絕則主動斷線並通知 UI 彈窗
            m_joined = false;
            m_socket->disconnectFromHost();
            emit joinRejected(reason);
            return;
        }
        m_joined = true;                                                // 正式進入已連線狀態
        m_userName = assignedName;                                      // 保存核准暱稱
        m_fileTransfer->setUserName(assignedName);                      // 建立專屬接收目錄 downloads_<暱稱>/
        emit joined(assignedName);                                      // 通知 UI 解鎖操作元件
        break;
    }
    case Protocol::PacketType::UserListSync: {                          // 線上名單同步
        QList<Protocol::UserInfo> users;
        in >> users;
        if (in.status() == QDataStream::Ok)
            emit userListUpdated(users);
        break;
    }
    case Protocol::PacketType::SystemNotice: {                          // 系統公告訊息
        QString text;
        in >> text;
        if (in.status() == QDataStream::Ok)
            emit systemNoticeReceived(text);
        break;
    }
    case Protocol::PacketType::ChatBroadcast: {                         // 群聊訊息（含歷史回放）
        Protocol::ChatMessage msg;
        in >> msg;
        if (in.status() == QDataStream::Ok)
            emit chatMessageReceived(msg);
        break;
    }
    case Protocol::PacketType::BookmarkSync: {                          // 重點書籤切換同步
        quint32 msgId = 0;
        bool bookmarked = false;
        QString byUser;
        in >> msgId >> bookmarked >> byUser;
        if (in.status() == QDataStream::Ok)
            emit bookmarkUpdated(msgId, bookmarked, byUser);
        break;
    }
    case Protocol::PacketType::FileUploadStartResp: {                   // 上傳核准與配發 fileId/版號
        QString tempId;
        quint32 fileId = 0;
        quint32 version = 0;
        bool ok = false;
        QString reason;
        in >> tempId >> fileId >> version >> ok >> reason;
        if (in.status() == QDataStream::Ok)
            m_fileTransfer->handleUploadStartResp(tempId, fileId, version, ok, reason);
        break;
    }
    case Protocol::PacketType::FileMetaBroadcast: {                     // 新共享檔案中繼資料
        Protocol::FileMeta meta;
        QSet<QString> targetUsers;
        in >> meta >> targetUsers;
        if (in.status() != QDataStream::Ok)
            return;
        m_fileMetas.insert(meta.fileId, meta);                          // 存入快取
        m_fileTargets.insert(meta.fileId, targetUsers);                 // 記錄應點開成員名單
        m_fileTransfer->handleFileMeta(meta);                           // 同步給檔案傳輸模組
        emitFileState(meta.fileId);                                     // 通知 UI 建立檔案卡片
        break;
    }
    case Protocol::PacketType::FileChunk: {                             // 收到伺服器轉發的 64 KB 檔案分塊
        quint32 fileId = 0;
        quint32 chunkIndex = 0;
        quint32 totalChunks = 0;
        QByteArray data;
        in >> fileId >> chunkIndex >> totalChunks >> data;
        if (in.status() == QDataStream::Ok)
            m_fileTransfer->handleFileChunk(fileId, chunkIndex, totalChunks, data);
        break;
    }
    case Protocol::PacketType::FileAckSync: {                           // 檔案已讀狀態同步更新
        quint32 fileId = 0;
        QSet<QString> openedUsers;
        QSet<QString> targetUsers;
        in >> fileId >> openedUsers >> targetUsers;
        if (in.status() != QDataStream::Ok)
            return;
        m_fileOpened.insert(fileId, openedUsers);                       // 更新已開啟名單快取
        m_fileTargets.insert(fileId, targetUsers);                      // 更新應開啟名單快取（成員離線時分母會縮小）
        emitFileState(fileId);                                          // 通知 UI 刷新檔案卡片狀態文字
        break;
    }
    case Protocol::PacketType::FileRemindNotify: {                      // 收到未讀檔案提醒
        quint32 fileId = 0;
        QString fileName;
        quint32 version = 0;
        QString fromUser;
        in >> fileId >> fileName >> version >> fromUser;
        if (in.status() == QDataStream::Ok)
            emit fileRemindReceived(fileId, fileName, version, fromUser);
        break;
    }
    case Protocol::PacketType::TodoSyncList: {                          // 全量待辦清單同步
        QList<Protocol::TodoItem> items;
        QSet<QString> onlineUsers;
        quint32 justCompletedId = 0;
        in >> items >> onlineUsers >> justCompletedId;
        if (in.status() == QDataStream::Ok)
            emit todoListUpdated(items, onlineUsers, justCompletedId);
        break;
    }
    case Protocol::PacketType::PomodoroSync: {                          // 同步番茄鐘倒數狀態
        Protocol::PomodoroState state;
        in >> state;
        if (in.status() == QDataStream::Ok)
            emit pomodoroUpdated(state);
        break;
    }
    default:                                                            // 忽略未知封包型態
        break;
    }
}

void ClientController::emitFileState(quint32 fileId)                    // 將指定檔案的完整資訊打包發給 UI
{
    if (!m_fileMetas.contains(fileId))
        return;
    emit fileAddedOrUpdated(m_fileMetas.value(fileId),
                            m_fileOpened.value(fileId),
                            m_fileTargets.value(fileId));
}
