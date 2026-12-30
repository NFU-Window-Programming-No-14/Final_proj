#include "client_ui.h"                                                  // 引入對應標頭檔

#include <QApplication>                                                 // 引入 Qt GUI 應用程式類別（main() 使用）
#include <QCloseEvent>                                                  // 引入視窗關閉事件類別
#include <QColorDialog>                                                 // 引入系統顏色選擇對話框
#include <QDateTime>                                                    // 引入時間戳記格式化
#include <QDesktopServices>                                             // 引入開啟本機資料夾功能
#include <QDir>                                                         // 引入資料夾路徑組合
#include <QEvent>                                                       // 引入通用事件類別（eventFilter）
#include <QFileDialog>                                                  // 引入選檔與另存新檔對話框
#include <QFileInfo>                                                    // 引入檔案副檔名與存在性判斷
#include <QFrame>                                                       // 引入框線容器元件
#include <QGroupBox>                                                    // 引入群組框元件（同步番茄鐘外框）
#include <QHBoxLayout>                                                  // 引入水平排版器
#include <QImageReader>                                                 // 引入影像讀取器（支援自動套用 EXIF 旋轉方向）
#include <QInputDialog>                                                 // 引入簡易文字輸入對話框（上傳備註）
#include <QKeyEvent>                                                    // 引入鍵盤事件（Enter 送出／Shift+Enter 換行）
#include <QLabel>                                                       // 引入文字標籤元件
#include <QLineEdit>                                                    // 引入單行文字輸入框
#include <QListWidget>                                                  // 引入列表元件
#include <QMessageBox>                                                  // 引入訊息提示與確認彈窗
#include <QMouseEvent>                                                  // 引入滑鼠事件（繪圖與迷你窗拖曳）
#include <QPainter>                                                     // 引入 2D 繪圖引擎
#include <QPaintEvent>                                                  // 引入重繪事件
#include <QPen>                                                         // 引入畫筆樣式設定
#include <QPlainTextEdit>                                               // 引入多行輸入框
#include <QProgressBar>                                                 // 引入進度條元件
#include <QPushButton>                                                  // 引入按鈕元件
#include <QResizeEvent>                                                 // 引入尺寸變更事件
#include <QScrollArea>                                                  // 引入捲動區域
#include <QScrollBar>                                                   // 引入捲軸元件（判斷是否自動捲底）
#include <QShowEvent>                                                   // 引入顯示事件
#include <QSpinBox>                                                     // 引入數字輸入框
#include <QSplitter>                                                    // 引入可拖曳分隔條（聊天區與右側欄比例）
#include <QStatusBar>                                                   // 引入主視窗底部狀態列
#include <QTabWidget>                                                   // 引入分頁控制項
#include <QTextCursor>                                                  // 引入文字游標（插入 Markdown 標記用）
#include <QTextDocument>                                                // 引入文字文件排版核心（計算最適高度用）
#include <QTextOption>                                                  // 引入自動換行策略設定
#include <QTimer>                                                       // 引入計時器
#include <QUrl>                                                         // 引入本機檔案 URI 轉換
#include <QVBoxLayout>                                                  // 引入垂直排版器
#include <QtMath>                                                       // 引入 qCeil 等數學輔助函式
#include <cmath>                                                        // 引入 std::atan2、std::cos、std::sin（箭頭角度）
#include <utility>                                                      // 引入 std::as_const（避免 Qt 容器 range-for 深拷貝）
#include <QInputMethodEvent>                                            // 引入輸入法組字事件（偵測中文未上屏 preedit 文字）

namespace {                                                             // 匿名命名空間：檔案內部常數
constexpr int kMaxUndoSteps = 20;                                       // 繪圖復原堆疊上限（防止大圖佔滿記憶體）
constexpr double kPi = 3.14159265358979323846;                          // 圓周率常數（計算箭頭雙翼夾角）
}                                                                       // 結束匿名命名空間

// =========================================================================
// AutoFitTextBrowser（自動貼合高度的富文字顯示元件）
// =========================================================================
AutoFitTextBrowser::AutoFitTextBrowser(QWidget *parent)                 // 建構函式
    : QTextBrowser(parent)
{
    setReadOnly(true);                                                  // 唯讀顯示訊息內容
    setOpenExternalLinks(false);                                        // 停用預設外部開連結行為
    setFrameShape(QFrame::NoFrame);                                     // 移除預設外框，由外部卡片統一畫框
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);                 // 關閉內層垂直捲軸（改由卡片自然長高）
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);               // 關閉內層水平捲軸
    setLineWrapMode(QTextEdit::WidgetWidth);                            // 依元件寬度自動折行
    setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);         // 長英數字串也能強制斷行避免撐爆寬度
    setStyleSheet(QStringLiteral("background: transparent; border: none;")); // 透明底色直接透出卡片背景
    document()->setDocumentMargin(2);                                   // 縮小內距讓排版更緊湊
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);          // 寬度隨父容器延展、高度由程式精算鎖定
}

void AutoFitTextBrowser::setHtmlContent(const QString &html)            // 更新 HTML 內容並重新貼合高度
{
    setHtml(html);                                                      // 套用排版完成的 HTML
    adjustHeightToContent();                                            // 立即計算並鎖定高度
}

QSize AutoFitTextBrowser::sizeHint() const                              // 回傳目前鎖定高度作為理想尺寸
{
    return QSize(260, minimumHeight());
}

QSize AutoFitTextBrowser::minimumSizeHint() const                       // 回傳最小尺寸
{
    return QSize(120, 24);
}

void AutoFitTextBrowser::resizeEvent(QResizeEvent *event)               // 寬度變化時重新折行計算高度
{
    QTextBrowser::resizeEvent(event);                                   // 先交由基底更新 viewport 尺寸
    adjustHeightToContent();                                            // 再依新寬度重算文字高度
}

void AutoFitTextBrowser::showEvent(QShowEvent *event)                   // 初次顯示時補算實際寬度下的高度
{
    QTextBrowser::showEvent(event);
    adjustHeightToContent();
}

void AutoFitTextBrowser::adjustHeightToContent()                        // 核心高度計算邏輯
{
    const int viewW = viewport()->width();                              // 取得實際可繪文字寬度
    const int targetW = (viewW > 20) ? viewW : qMax(180, width() - frameWidth() * 2); // 尚未佈局完先給安全寬度
    document()->setTextWidth(static_cast<qreal>(targetW));              // 設定文件寬度觸發折行排版
    const int docH = qCeil(document()->size().height());                // 無條件進位取得排版後文字總高度
    const int totalH = qMax(24, docH + frameWidth() * 2 + 6);           // 加上框線與微幅緩衝防底字切邊
    if (minimumHeight() != totalH || maximumHeight() != totalH) {       // 高度確實改變才寫入，避免無窮重繪
        setFixedHeight(totalH);                                         // 固定上下限高度一致
        updateGeometry();                                               // 通知外層 QVBoxLayout 重新配置版面
    }
}

// =========================================================================
// ChatCardWidget（單筆聊天訊息卡片）
// =========================================================================
ChatCardWidget::ChatCardWidget(const Protocol::ChatMessage &msg,        // 建構函式
                               bool isSelf,
                               QWidget *parent)
    : QWidget(parent)
    , m_msg(msg)
    , m_isSelf(isSelf)
{
    setObjectName(QStringLiteral("chatCard"));                          // 指定物件名方便樣式表精準套用外框
    setAttribute(Qt::WA_StyledBackground, true);                        // 允許 QWidget 子類繪製 stylesheet 背景色
    m_headerLabel = new QLabel(this);                                   // 建立上方「發送者 [狀態] 時間」標題
    m_headerLabel->setTextFormat(Qt::RichText);                         // 啟用富文字讓狀態與時間各自上色
    m_headerLabel->setWordWrap(true);                                   // 狀態文字過長時自動折行，避免擠壓書籤鈕
    updateHeader();                                                     // 交給統一的函式組裝標題文字

    m_bookmarkBtn = new QPushButton(this);                              // 建立重點書籤切換按鈕
    m_bookmarkBtn->setFixedSize(74, 24);                                // 固定按鈕尺寸保持對齊
    m_bookmarkBtn->setCursor(Qt::PointingHandCursor);                   // 滑鼠移上顯示手指游標

    auto *topRow = new QHBoxLayout();                                   // 卡片頂部列：標題 + 右側書籤鈕
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->addWidget(m_headerLabel, 1);                                // stretch=1 把按鈕推到最右側
    topRow->addWidget(m_bookmarkBtn);

    m_bodyView = new AutoFitTextBrowser(this);                          // 建立內容渲染器
    m_bodyView->setHtmlContent(MessageFormatter::toHtml(msg.content));  // 套用 Markdown 與 C++ 語法上色

    auto *layout = new QVBoxLayout(this);                               // 卡片內部垂直排版
    layout->setContentsMargins(10, 8, 10, 8);                           // 設定卡片內距
    layout->setSpacing(4);                                              // 標題列與內文間距
    layout->addLayout(topRow);
    layout->addWidget(m_bodyView);

    connect(m_bookmarkBtn, &QPushButton::clicked, this, [this]() {      // 按下按鈕送出反轉後的目標書籤狀態
        emit bookmarkToggleRequested(m_msg.msgId, !m_msg.isBookmarked);
    });

    setBookmarked(msg.isBookmarked);                                    // 初始化書籤顯示與外框配色
}

void ChatCardWidget::setBookmarked(bool bookmarked)                     // 更新書籤 UI 狀態
{
    m_msg.isBookmarked = bookmarked;                                    // 同步更新內部資料副本
    m_bookmarkBtn->setText(bookmarked ? QStringLiteral("★ 重點")        // 已標記顯示實心星
                                      : QStringLiteral("☆ 書籤"));      // 未標記顯示空心星
    applyStyle();                                                       // 重新套用卡片底色與邊框
}

void ChatCardWidget::setSenderStatus(const QString &statusText)         // 同步更新發送者目前的個人狀態
{
    const QString cleaned = statusText.trimmed();                       // 去除前後空白，避免顯示空方括號 []
    if (m_senderStatus == cleaned)                                      // 內容未變就略過（防止打字廣播造成重複重繪）
        return;
    m_senderStatus = cleaned;
    updateHeader();
}

void ChatCardWidget::updateHeader()                                     // 組裝「發送者 (你) [狀態] 時間」
{
    const QString timeStr = QDateTime::fromMSecsSinceEpoch(m_msg.timestampMs)
    .toString(QStringLiteral("HH:mm"));
    const QString statusHtml = m_senderStatus.isEmpty()
                                   ? QString()
                                   : QStringLiteral("  <span style='color:#2563eb;'>[%1]</span>")
                                         .arg(m_senderStatus.toHtmlEscaped());
    m_headerLabel->setText(
        QStringLiteral("%1%2%3  <span style='color:#666;'>%4</span>")
            .arg(m_msg.sender.toHtmlEscaped(),
                 m_isSelf ? QStringLiteral(" (你)") : QString(),
                 statusHtml,
                 timeStr));
}

void ChatCardWidget::applyStyle()                                       // 依狀態切換卡片樣式表
{
    const QString bg = m_isSelf ? QStringLiteral("#eaf4ff")             // 自己的訊息使用淺藍底色區隔
                                : QStringLiteral("#ffffff");            // 他人訊息使用白底
    const QString border = m_msg.isBookmarked ? QStringLiteral("#f0a500") // 已標重點使用醒目琥珀色外框
                                              : QStringLiteral("#d6dbe3"); // 一般訊息使用柔和灰框
    const int borderW = m_msg.isBookmarked ? 2 : 1;                     // 重點訊息加粗邊框提高辨識度

    setStyleSheet(QStringLiteral(
                      "#chatCard { background-color: %1; border: %2px solid %3; border-radius: 8px; }")
                      .arg(bg)
                      .arg(borderW)
                      .arg(border));
}

// =========================================================================
// FileCardWidget（共享檔案卡片）
// =========================================================================
FileCardWidget::FileCardWidget(const Protocol::FileMeta &meta,          // 建構函式
                               const QString &selfUser,
                               QWidget *parent)
    : QWidget(parent)
    , m_meta(meta)
    , m_selfUser(selfUser)
{
    setObjectName(QStringLiteral("fileCard"));
    setAttribute(Qt::WA_StyledBackground, true);
    setStyleSheet(QStringLiteral(
        "#fileCard { background-color: #f7f9fc; border: 1px solid #cbd5e1; border-radius: 8px; }"));

    m_titleLabel = new QLabel(this);                                    // 顯示檔名、版號與檔案大小
    m_titleLabel->setWordWrap(true);                                    // 長檔名自動折行
    QFont titleFont = m_titleLabel->font();
    titleFont.setBold(true);                                            // 粗體凸顯檔名
    m_titleLabel->setFont(titleFont);

    m_metaLabel = new QLabel(this);                                     // 顯示上傳者與備註
    m_metaLabel->setWordWrap(true);
    m_metaLabel->setStyleSheet(QStringLiteral("color: #475569; font-size: 12px;"));

    m_ackLabel = new QLabel(this);                                      // 顯示「已開啟 X/Y」與未讀名單
    m_ackLabel->setWordWrap(true);
    m_ackLabel->setStyleSheet(QStringLiteral("font-size: 12px;"));

    m_progressBar = new QProgressBar(this);                             // 上傳／下載進度條
    m_progressBar->setRange(0, 100);
    m_progressBar->setFixedHeight(14);                                  // 維持精巧高度
    m_progressBar->setVisible(false);                                   // 無傳輸時先隱藏

    m_openBtn = new QPushButton(                                        // 圖片顯示「看圖標註」，一般檔顯示「開啟」
        meta.isImage ? QStringLiteral("看圖標註") : QStringLiteral("開啟檔案"), this);
    m_remindBtn = new QPushButton(QStringLiteral("提醒未讀"), this);     // 提醒尚未點開的成員

    auto *btnRow = new QHBoxLayout();                                   // 底部按鈕列
    btnRow->addWidget(m_openBtn);
    btnRow->addWidget(m_remindBtn);
    btnRow->addStretch(1);

    auto *layout = new QVBoxLayout(this);                               // 卡片內部垂直排版
    layout->setContentsMargins(10, 8, 10, 8);
    layout->setSpacing(4);
    layout->addWidget(m_titleLabel);
    layout->addWidget(m_metaLabel);
    layout->addWidget(m_ackLabel);
    layout->addWidget(m_progressBar);
    layout->addLayout(btnRow);

    connect(m_openBtn, &QPushButton::clicked, this, [this]() {          // 點擊開啟通知控制器（開檔後才送已讀）
        emit openRequested(m_meta.fileId);
    });
    connect(m_remindBtn, &QPushButton::clicked, this, [this]() {        // 點擊提醒通知伺服器推送未讀者
        emit remindRequested(m_meta.fileId);
    });

    updateStatus(meta, {}, {});                                         // 初始化文字顯示
}

void FileCardWidget::updateStatus(const Protocol::FileMeta &meta,       // 刷新檔案資訊與已開啟狀態
                                  const QSet<QString> &openedUsers,
                                  const QSet<QString> &targetUsers)
{
    m_meta = meta;                                                      // 同步最新中繼資料
    m_titleLabel->setText(QStringLiteral("%1  [v%2]  (%3)")
                              .arg(meta.fileName)
                              .arg(meta.version)
                              .arg(Protocol::formatFileSize(meta.fileSize)));

    QString metaText = QStringLiteral("上傳者：%1").arg(meta.uploader);  // 組合上傳者文字
    if (!meta.note.isEmpty())                                           // 若有備註則附加上去
        metaText += QStringLiteral(" ｜ 備註：%1").arg(meta.note);
    m_metaLabel->setText(metaText);

    QStringList unread;                                                 // 收集尚未點開確認的成員名單
    for (const QString &u : std::as_const(targetUsers)) {
        if (!openedUsers.contains(u))
            unread.append(u);
    }
    unread.sort(Qt::CaseInsensitive);                                   // 排序讓名單顯示穩定一致

    if (targetUsers.isEmpty()) {                                        // 尚無其他成員需要確認
        m_ackLabel->setText(QStringLiteral("狀態：目前無其他在線成員需確認"));
        m_ackLabel->setStyleSheet(QStringLiteral("color: #64748b; font-size: 12px;"));
        m_remindBtn->setEnabled(false);                                 // 無人可提醒時停用按鈕
        return;
    }

    QString statusPrefix;                                               // 依本機身分加上個人閱讀狀態
    QString color = QStringLiteral("#0f766e");                          // 預設完成綠色
    if (m_selfUser == meta.uploader) {                                  // 上傳者視角
        statusPrefix = unread.isEmpty() ? QStringLiteral("全員已點開") : QStringLiteral("等待確認");
        color = unread.isEmpty() ? QStringLiteral("#0f766e") : QStringLiteral("#b45309");
    } else if (openedUsers.contains(m_selfUser)) {                      // 已點開視角
        statusPrefix = QStringLiteral("你已開啟");
    } else {                                                            // 尚未點開視角（醒目提示）
        statusPrefix = QStringLiteral("你尚未開啟");
        color = QStringLiteral("#dc2626");                              // 紅色提醒
    }

    QString detail = QStringLiteral("%1 ｜ 已開啟 %2/%3")               // 組出比例文字
                         .arg(statusPrefix)
                         .arg(openedUsers.size())
                         .arg(targetUsers.size());
    if (!unread.isEmpty())                                              // 列出還沒點開的成員名字
        detail += QStringLiteral("（未讀：%1）").arg(unread.join(QStringLiteral("、")));

    m_ackLabel->setText(detail);
    m_ackLabel->setStyleSheet(QStringLiteral("color: %1; font-size: 12px;").arg(color));
    const bool hasRead = (m_selfUser == meta.uploader)                  // 上傳者預設視為已讀
                         || openedUsers.contains(m_selfUser);           // 其餘成員必須自己已點開過
    bool hasOtherUnread = false;                                        // 檢查是否還有「除自己以外」的人未讀
    for (const QString &u : std::as_const(unread)) {
        if (u != m_selfUser) {
            hasOtherUnread = true;
            break;
        }
    }
    m_remindBtn->setEnabled(hasRead && hasOtherUnread);                 // 必須「自己已讀」且「還有其他人未讀」才啟用
}

void FileCardWidget::setProgress(int percent, bool isUpload)            // 更新上傳或下載進度條
{
    m_progressBar->setVisible(percent < 100);                           // 傳到 100% 後自動隱藏進度條
    m_progressBar->setValue(qBound(0, percent, 100));                   // 鉗制在 0~100 區間防異常
    m_progressBar->setFormat(isUpload ? QStringLiteral("上傳中 %p%")    // 顯示上傳或下載字樣
                                      : QStringLiteral("接收中 %p%"));
}

// =========================================================================
// ImageCanvasWidget（雙圖層繪圖畫布：底圖唯讀＋透明標註層）
// =========================================================================
ImageCanvasWidget::ImageCanvasWidget(QWidget *parent)                   // 建構函式
    : QWidget(parent)
{
    setMinimumSize(480, 320);                                           // 確保畫布有足夠檢視空間
    setMouseTracking(false);                                            // 只在按住滑鼠左鍵時接收移動事件
    setAttribute(Qt::WA_OpaquePaintEvent, true);                        // 我們會塗滿整張背景，避免重繪閃爍
}

bool ImageCanvasWidget::loadImage(const QString &path)                  // 載入原始底圖
{
    QImageReader reader(path);                                          // 使用 QImageReader 載入圖片
    reader.setAutoTransform(true);                                      // 自動依照手機照片 EXIF 方向旋轉擺正
    const QImage img = reader.read();                                   // 讀取影像資料
    if (img.isNull())                                                   // 載入失敗則回傳 false
        return false;

    m_baseImage = img;                                                  // 儲存第一層唯讀底圖
    m_overlay = QImage(m_baseImage.size(), QImage::Format_ARGB32_Premultiplied); // 建立同尺寸支援透明度的標註層
    m_overlay.fill(Qt::transparent);                                    // 初始全透明，完整顯示底圖
    m_undoStack.clear();                                                // 清空舊的復原紀錄
    update();                                                           // 觸發重繪
    return true;
}

void ImageCanvasWidget::undo()                                          // 復原上一步繪圖
{
    if (m_undoStack.isEmpty())                                          // 無歷史快照則略過
        return;
    m_overlay = m_undoStack.takeLast();                                 // 彈出並還原前一張透明層快照
    update();                                                           // 觸發重繪
}

void ImageCanvasWidget::clearOverlay()                                  // 清空所有標註筆跡
{
    if (m_overlay.isNull())
        return;
    pushUndoSnapshot();                                                 // 先存快照，誤按清除還能復原
    m_overlay.fill(Qt::transparent);                                    // 清成全透明（底圖絲毫不受影響）
    update();
    emit canvasModified();
}

QImage ImageCanvasWidget::buildFlattenedImage(bool flattenToRgb) const  // 將雙圖層合成為最終圖片
{
    if (m_baseImage.isNull())
        return {};

    QImage result(m_baseImage.size(), QImage::Format_ARGB32_Premultiplied); // 建立輸出畫布
    result.fill(flattenToRgb ? Qt::white : Qt::transparent);            // JPG 轉存無透明通道時墊白底
    QPainter p(&result);                                                // 開啟繪製器
    p.drawImage(0, 0, m_baseImage);                                     // 先畫底層原圖
    p.drawImage(0, 0, m_overlay);                                       // 再疊加上層標註筆跡
    p.end();

    return flattenToRgb ? result.convertToFormat(QImage::Format_RGB32) : result; // JPG 輸出時轉為 RGB32
}

void ImageCanvasWidget::paintEvent(QPaintEvent *event)                  // 畫面重繪流程
{
    Q_UNUSED(event);
    QPainter painter(this);                                             // 在畫布元件上繪製
    painter.fillRect(rect(), QColor(34, 39, 46));                       // 以深灰色填滿空白邊框區

    if (m_baseImage.isNull())                                           // 無圖時不繪製
        return;

    const QRect dst = targetRect();                                     // 取得等比例置中顯示矩形
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);       // 縮放圖片時啟用平滑濾鏡
    painter.drawImage(dst, m_baseImage);                                // 第一步：繪製唯讀底圖

    if (m_isDrawing && m_tool != DrawTool::Pen && m_tool != DrawTool::Eraser) { // 若正在拖曳幾何圖形
        QImage preview = m_overlay;                                     // 複製暫時標註層繪製預覽（不污染原層）
        QPainter pp(&preview);
        drawShape(pp, m_tool, m_startPt, m_currentPt);                  // 在原圖座標系繪製預覽，粗細與成品一致
        pp.end();
        painter.drawImage(dst, preview);                                // 第二步：疊加預覽標註層
    } else {
        painter.drawImage(dst, m_overlay);                              // 第二步：疊加正式透明標註層
    }
}

void ImageCanvasWidget::mousePressEvent(QMouseEvent *event)             // 滑鼠按下開始繪圖
{
    if (event->button() != Qt::LeftButton || m_baseImage.isNull())      // 只處理左鍵
        return;

    const QPointF pt = widgetToImage(event->position());                // 轉成原圖像素座標
    pushUndoSnapshot();                                                 // 落筆前先存一張快照供復原
    m_isDrawing = true;
    m_startPt = pt;
    m_lastPt = pt;
    m_currentPt = pt;

    if (m_tool == DrawTool::Pen || m_tool == DrawTool::Eraser) {        // 畫筆/橡皮擦按下立刻點下一點
        QPainter p(&m_overlay);
        if (m_tool == DrawTool::Eraser) {
            p.setCompositionMode(QPainter::CompositionMode_Clear);      // Clear 模式只把透明層擦成透明，不傷底圖
            p.setPen(QPen(Qt::transparent, m_penWidth * 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        } else {
            p.setRenderHint(QPainter::Antialiasing, true);              // 開啟抗鋸齒讓筆跡滑順
            p.setPen(QPen(m_penColor, m_penWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        }
        p.drawPoint(pt);
        p.end();
        update();
    }
}

void ImageCanvasWidget::mouseMoveEvent(QMouseEvent *event)              // 滑鼠拖曳過程
{
    if (!m_isDrawing || !(event->buttons() & Qt::LeftButton) || m_baseImage.isNull())
        return;

    const QPointF pt = widgetToImage(event->position());                // 轉成原圖像素座標
    if (m_tool == DrawTool::Pen || m_tool == DrawTool::Eraser) {        // 連續線段模式直接畫在透明層
        QPainter p(&m_overlay);
        if (m_tool == DrawTool::Eraser) {
            p.setCompositionMode(QPainter::CompositionMode_Clear);      // 僅清除標註層像素
            p.setPen(QPen(Qt::transparent, m_penWidth * 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        } else {
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setPen(QPen(m_penColor, m_penWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        }
        p.drawLine(m_lastPt, pt);                                       // 連線上一個座標到目前座標
        p.end();
        m_lastPt = pt;                                                  // 更新前一點座標
    } else {
        m_currentPt = pt;                                               // 幾何圖形只更新終點，由 paintEvent 畫預覽
    }
    update();                                                           // 觸發重繪
}

void ImageCanvasWidget::mouseReleaseEvent(QMouseEvent *event)           // 滑鼠放開完成落筆
{
    if (event->button() != Qt::LeftButton || !m_isDrawing)
        return;

    m_currentPt = widgetToImage(event->position());                     // 取得放開瞬間的原圖座標
    if (m_tool != DrawTool::Pen && m_tool != DrawTool::Eraser) {        // 幾何圖形在放開時正式寫入標註層
        QPainter p(&m_overlay);
        drawShape(p, m_tool, m_startPt, m_currentPt);
        p.end();
    }
    m_isDrawing = false;
    update();
    emit canvasModified();
}

QRect ImageCanvasWidget::targetRect() const                             // 計算圖片在元件內等比例置中顯示區域
{
    if (m_baseImage.isNull() || width() <= 0 || height() <= 0)
        return {};
    const QSize scaled = m_baseImage.size().scaled(size(), Qt::KeepAspectRatio); // 等比例縮放至視窗內
    const int x = (width() - scaled.width()) / 2;                       // 水平置中起點
    const int y = (height() - scaled.height()) / 2;                     // 垂直置中起點
    return QRect(x, y, scaled.width(), scaled.height());
}

QPointF ImageCanvasWidget::widgetToImage(const QPointF &pos) const      // 視窗座標 -> 原圖像素座標
{
    const QRect dst = targetRect();                                     // 取得目前顯示矩形
    if (dst.width() <= 0 || dst.height() <= 0 || m_baseImage.isNull())  // 防止除以零
        return QPointF(0, 0);

    const qreal sx = static_cast<qreal>(m_baseImage.width()) / dst.width();   // X 軸縮放比例
    const qreal sy = static_cast<qreal>(m_baseImage.height()) / dst.height(); // Y 軸縮放比例
    const qreal ix = qBound(0.0, (pos.x() - dst.x()) * sx, static_cast<qreal>(m_baseImage.width() - 1));
    const qreal iy = qBound(0.0, (pos.y() - dst.y()) * sy, static_cast<qreal>(m_baseImage.height() - 1));
    return QPointF(ix, iy);                                             // 回傳鉗制在原圖範圍內的像素座標
}

void ImageCanvasWidget::pushUndoSnapshot()                              // 壓入復原快照
{
    if (m_overlay.isNull())
        return;
    if (m_undoStack.size() >= kMaxUndoSteps)                            // 超過上限丟棄最舊一步
        m_undoStack.removeFirst();
    m_undoStack.append(m_overlay.copy());                               // 深拷貝當前透明層
}

void ImageCanvasWidget::drawShape(QPainter &painter,                    // 繪製幾何圖形（圓圈／方框／箭頭）
                                  DrawTool tool,
                                  const QPointF &start,
                                  const QPointF &end) const
{
    painter.setRenderHint(QPainter::Antialiasing, true);                // 開啟抗鋸齒
    painter.setPen(QPen(m_penColor, m_penWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);                                      // 只畫外框不填滿內部

    const QRectF r = QRectF(start, end).normalized();                   // normalized() 支援任意方向拖曳
    switch (tool) {
    case DrawTool::Circle:                                              // 繪製圓圈／橢圓框
        painter.drawEllipse(r);
        break;
    case DrawTool::Rect:                                                // 繪製矩形框
        painter.drawRect(r);
        break;
    case DrawTool::Arrow:                                               // 繪製指向箭頭
        drawArrow(painter, start, end);
        break;
    default:
        break;
    }
}

void ImageCanvasWidget::drawArrow(QPainter &painter,                    // 繪製箭桿與箭頭兩側短翼
                                  const QPointF &start,
                                  const QPointF &end) const
{
    const qreal dx = end.x() - start.x();                               // X 方向向量
    const qreal dy = end.y() - start.y();                               // Y 方向向量
    if (qFuzzyIsNull(dx) && qFuzzyIsNull(dy))                           // 起終點重合時不繪製避免異常角度
        return;

    painter.drawLine(start, end);                                       // 先畫主線身
    const double angle = std::atan2(dy, dx);                            // 計算箭頭指向角度（弧度）
    const double headLen = qMax(14.0, static_cast<double>(m_penWidth) * 3.5); // 箭頭長度隨畫筆粗細縮放
    const double spread = kPi / 6.0;                                    // 雙翼夾角 ±30 度

    const QPointF p1(end.x() - headLen * std::cos(angle - spread),      // 左翼端點
                     end.y() - headLen * std::sin(angle - spread));
    const QPointF p2(end.x() - headLen * std::cos(angle + spread),      // 右翼端點
                     end.y() - headLen * std::sin(angle + spread));
    painter.drawLine(end, p1);                                          // 畫出左翼
    painter.drawLine(end, p2);                                          // 畫出右翼
}

// =========================================================================
// ImageAnnotatorWindow（獨立看圖＋標註＋升版回傳視窗）
// =========================================================================
ImageAnnotatorWindow::ImageAnnotatorWindow(const Protocol::FileMeta &meta, // 建構函式
                                           const QString &localPath,
                                           const QString &saveDir,
                                           QWidget *parent)
    : QWidget(parent)
    , m_meta(meta)
    , m_saveDir(saveDir)
{
    setAttribute(Qt::WA_DeleteOnClose, true);                           // 關閉視窗時自動釋放記憶體
    setWindowTitle(QStringLiteral("看圖標註 - %1 (v%2)").arg(meta.fileName).arg(meta.version));
    resize(860, 620);

    m_canvas = new ImageCanvasWidget(this);                             // 建立雙圖層畫布
    m_loaded = m_canvas->loadImage(localPath);                          // 載入指定圖片

    auto *penBtn = new QPushButton(QStringLiteral("畫筆"), this);       // 工具切換按鈕群
    auto *circleBtn = new QPushButton(QStringLiteral("圓圈"), this);
    auto *rectBtn = new QPushButton(QStringLiteral("方框"), this);
    auto *arrowBtn = new QPushButton(QStringLiteral("箭頭"), this);
    auto *eraserBtn = new QPushButton(QStringLiteral("橡皮擦"), this);

    m_colorBtn = new QPushButton(QStringLiteral("顏色"), this);         // 調色盤按鈕
    m_colorBtn->setStyleSheet(QStringLiteral("background-color: #eb3b3b; color: white;"));

    auto *widthSpin = new QSpinBox(this);                               // 畫筆粗細微調框
    widthSpin->setRange(1, 30);
    widthSpin->setValue(4);
    widthSpin->setPrefix(QStringLiteral("粗細 "));

    auto *undoBtn = new QPushButton(QStringLiteral("復原"), this);      // 復原上一步
    auto *clearBtn = new QPushButton(QStringLiteral("清除標註"), this); // 清空標註層（不傷原圖）

    auto *toolBar = new QHBoxLayout();                                  // 上方工具列排版
    toolBar->addWidget(penBtn);
    toolBar->addWidget(circleBtn);
    toolBar->addWidget(rectBtn);
    toolBar->addWidget(arrowBtn);
    toolBar->addWidget(eraserBtn);
    toolBar->addSpacing(8);
    toolBar->addWidget(m_colorBtn);
    toolBar->addWidget(widthSpin);
    toolBar->addStretch(1);
    toolBar->addWidget(undoBtn);
    toolBar->addWidget(clearBtn);

    m_noteEdit = new QLineEdit(this);                                   // 回傳聊天室時附帶的備註
    m_noteEdit->setPlaceholderText(QStringLiteral("選填：輸入標註說明（例如：請修改紅圈這段）"));
    auto *saveBtn = new QPushButton(QStringLiteral("另存圖片"), this);
    auto *sendBackBtn = new QPushButton(QStringLiteral("回傳聊天室 (自動升版)"), this);

    auto *bottomBar = new QHBoxLayout();                                // 下方匯出與回傳操作列
    bottomBar->addWidget(m_noteEdit, 1);
    bottomBar->addWidget(saveBtn);
    bottomBar->addWidget(sendBackBtn);

    auto *root = new QVBoxLayout(this);                                 // 主體垂直排版
    root->addLayout(toolBar);
    root->addWidget(m_canvas, 1);                                       // 畫布佔滿中央空間
    root->addLayout(bottomBar);

    connect(penBtn, &QPushButton::clicked, this, [this]() { m_canvas->setTool(ImageCanvasWidget::DrawTool::Pen); });
    connect(circleBtn, &QPushButton::clicked, this, [this]() { m_canvas->setTool(ImageCanvasWidget::DrawTool::Circle); });
    connect(rectBtn, &QPushButton::clicked, this, [this]() { m_canvas->setTool(ImageCanvasWidget::DrawTool::Rect); });
    connect(arrowBtn, &QPushButton::clicked, this, [this]() { m_canvas->setTool(ImageCanvasWidget::DrawTool::Arrow); });
    connect(eraserBtn, &QPushButton::clicked, this, [this]() { m_canvas->setTool(ImageCanvasWidget::DrawTool::Eraser); });
    connect(widthSpin, &QSpinBox::valueChanged, m_canvas, &ImageCanvasWidget::setPenWidth);
    connect(undoBtn, &QPushButton::clicked, m_canvas, &ImageCanvasWidget::undo);
    connect(clearBtn, &QPushButton::clicked, m_canvas, &ImageCanvasWidget::clearOverlay);
    connect(m_colorBtn, &QPushButton::clicked, this, [this]() {         // 彈出顏色選擇器
        const QColor chosen = QColorDialog::getColor(m_currentColor, this, QStringLiteral("選擇標註顏色"));
        if (!chosen.isValid())
            return;
        m_currentColor = chosen;
        m_canvas->setPenColor(chosen);
        const QString textColor = chosen.lightness() > 140 ? QStringLiteral("black") : QStringLiteral("white");
        m_colorBtn->setStyleSheet(QStringLiteral("background-color: %1; color: %2;").arg(chosen.name(), textColor));
    });
    connect(saveBtn, &QPushButton::clicked, this, &ImageAnnotatorWindow::onSaveLocal);
    connect(sendBackBtn, &QPushButton::clicked, this, &ImageAnnotatorWindow::onSendBack);
}

void ImageAnnotatorWindow::onSaveLocal()                                // 合併雙圖層後另存新檔
{
    const QString suggest = Protocol::makeVersionedFileName(m_meta.fileName, m_meta.version + 1);
    const QString outPath = QFileDialog::getSaveFileName(
        this, QStringLiteral("另存標註圖片"), suggest, QStringLiteral("Images (*.png *.jpg *.jpeg *.bmp)"));
    if (outPath.isEmpty())
        return;

    const QString ext = QFileInfo(outPath).suffix().toLower();          // 檢查副檔名是否為無透明通道格式
    const bool isJpg = (ext == QStringLiteral("jpg") || ext == QStringLiteral("jpeg"));
    if (!m_canvas->buildFlattenedImage(isJpg).save(outPath)) {
        QMessageBox::warning(this, QStringLiteral("儲存失敗"), QStringLiteral("無法寫入圖片至：%1").arg(outPath));
        return;
    }
    QMessageBox::information(this, QStringLiteral("已儲存"), QStringLiteral("標註圖片已儲存。"));
}

void ImageAnnotatorWindow::onSendBack()                                 // 匯出暫存檔並沿用原檔名回傳自動升版
{
    QDir().mkpath(m_saveDir);                                           // 確保暫存目錄存在
    const QString cleanName = Protocol::sanitizeFileName(m_meta.fileName);
    const QString tempName = QStringLiteral("annotated_%1_%2")          // 暫存檔加時間戳記防覆蓋本機原檔
                                 .arg(QDateTime::currentMSecsSinceEpoch())
                                 .arg(cleanName);
    const QString tempPath = QDir(m_saveDir).filePath(tempName);

    const QString ext = QFileInfo(cleanName).suffix().toLower();
    const bool isJpg = (ext == QStringLiteral("jpg") || ext == QStringLiteral("jpeg"));
    if (!m_canvas->buildFlattenedImage(isJpg).save(tempPath)) {
        QMessageBox::warning(this, QStringLiteral("匯出失敗"), QStringLiteral("無法建立暫存標註圖片。"));
        return;
    }

    const QString note = m_noteEdit->text().trimmed().isEmpty()         // 未填備註則自動補上預設說明
                             ? QStringLiteral("標註回覆 v%1").arg(m_meta.version)
                             : m_noteEdit->text().trimmed();
    emit uploadRequested(tempPath, note, m_meta.fileName);              // 傳入原檔名讓 Server 把版號自動 +1
    close();                                                            // 回傳觸發後關閉標註視窗
}

// =========================================================================
// FloatingMiniWindow（無邊框置頂可拖曳懸浮迷你窗）
// =========================================================================
FloatingMiniWindow::FloatingMiniWindow(QWidget *parent)                 // 建構函式
    : QWidget(parent, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint) // 置頂無邊框工具視窗
{
    setObjectName(QStringLiteral("miniWin"));
    setAttribute(Qt::WA_StyledBackground, true);
    setStyleSheet(QStringLiteral(
        "#miniWin { background-color: #1e293b; border: 1px solid #475569; border-radius: 10px; }"
        "QLabel { color: #f8fafc; }"));
    setFixedSize(230, 118);                                             // 固定精巧尺寸不擋桌面

    m_phaseLabel = new QLabel(QStringLiteral("專注中"), this);
    m_phaseLabel->setStyleSheet(QStringLiteral("color: #93c5fd; font-size: 12px; font-weight: bold;"));

    m_timeLabel = new QLabel(QStringLiteral("25:00"), this);
    m_timeLabel->setStyleSheet(QStringLiteral("font-size: 26px; font-weight: bold;"));

    m_summaryLabel = new QLabel(QStringLiteral("未讀 0 ｜ 待辦 0"), this);
    m_summaryLabel->setStyleSheet(QStringLiteral("color: #cbd5e1; font-size: 11px;"));

    m_toggleBtn = new QPushButton(QStringLiteral("開始"), this);
    auto *restoreBtn = new QPushButton(QStringLiteral("主視窗"), this);

    auto *topRow = new QHBoxLayout();
    topRow->addWidget(m_phaseLabel);
    topRow->addStretch(1);
    topRow->addWidget(m_summaryLabel);

    auto *btnRow = new QHBoxLayout();
    btnRow->addWidget(m_toggleBtn, 1);
    btnRow->addWidget(restoreBtn, 1);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(12, 10, 12, 10);
    root->setSpacing(4);
    root->addLayout(topRow);
    root->addWidget(m_timeLabel, 0, Qt::AlignCenter);
    root->addLayout(btnRow);

    connect(m_toggleBtn, &QPushButton::clicked, this, &FloatingMiniWindow::pomodoroToggleRequested);
    connect(restoreBtn, &QPushButton::clicked, this, &FloatingMiniWindow::restoreRequested);
}

void FloatingMiniWindow::updatePomodoro(const Protocol::PomodoroState &state) // 同步迷你窗倒數顯示
{
    QString phaseText = QStringLiteral("閒置");
    if (state.phase == Protocol::PomodoroPhase::Focus)
        phaseText = QStringLiteral("專注中");
    else if (state.phase == Protocol::PomodoroPhase::Break)
        phaseText = QStringLiteral("休息中");

    m_phaseLabel->setText(state.demoFastMode ? phaseText + QStringLiteral(" (快轉)") : phaseText);
    const quint32 mins = state.remainingSec / 60;
    const quint32 secs = state.remainingSec % 60;
    m_timeLabel->setText(QStringLiteral("%1:%2")
                             .arg(mins, 2, 10, QLatin1Char('0'))
                             .arg(secs, 2, 10, QLatin1Char('0')));
    m_toggleBtn->setText(state.running ? QStringLiteral("暫停") : QStringLiteral("開始"));
}

void FloatingMiniWindow::updateSummary(int unreadCount, int pendingTodoCount) // 同步未讀與待辦數量
{
    m_summaryLabel->setText(QStringLiteral("未讀 %1 ｜ 待辦 %2").arg(unreadCount).arg(pendingTodoCount));
}

void FloatingMiniWindow::mousePressEvent(QMouseEvent *event)            // 記錄拖曳起點偏移
{
    if (event->button() == Qt::LeftButton) {
        m_dragging = true;
        m_dragOffset = event->globalPosition().toPoint() - frameGeometry().topLeft();
    }
    QWidget::mousePressEvent(event);
}

void FloatingMiniWindow::mouseMoveEvent(QMouseEvent *event)             // 拖曳移動迷你窗位置
{
    if (m_dragging && (event->buttons() & Qt::LeftButton))
        move(event->globalPosition().toPoint() - m_dragOffset);
    QWidget::mouseMoveEvent(event);
}

void FloatingMiniWindow::mouseReleaseEvent(QMouseEvent *event)          // 結束拖曳
{
    m_dragging = false;
    QWidget::mouseReleaseEvent(event);
}

// =========================================================================
// MainWindow（客戶端主視窗實作）
// =========================================================================
MainWindow::MainWindow(QWidget *parent)                                 // 建構函式
    : QMainWindow(parent)
    , m_controller(new ClientController(this))                          // 建立網路控制器
    , m_miniWindow(new FloatingMiniWindow())                            // 建立獨立置頂迷你窗（關閉主窗時手動釋放）
    , m_typingStopTimer(new QTimer(this))                               // 建立輸入停止防抖計時器
{
    setWindowTitle(QStringLiteral("chat - Client"));                    // 統一視窗標題格式
    resize(1120, 720);

    m_typingStopTimer->setSingleShot(true);                             // 僅觸發一次
    m_typingStopTimer->setInterval(2500);                               // 停筆 2.5 秒自動清除正在輸入提示

    buildUi();                                                          // 建立介面元件
    wireSignals();                                                      // 綁定所有信號與槽
    setControlsEnabled(false);                                          // 初始為離線狀態，鎖住聊天與協作控制項
    statusBar()->showMessage(QStringLiteral("請輸入伺服器位址與暱稱後連線。"));
}

MainWindow::~MainWindow()                                               // 解構函式
{
    delete m_miniWindow;                                                // 釋放未設 parent 的迷你窗
    m_miniWindow = nullptr;
}

void MainWindow::buildUi()                                              // 組裝主視窗版面配置
{
    auto *central = new QWidget(this);                                  // 建立 QMainWindow 中央承載容器
    setCentralWidget(central);

    // ----- 頂部連線與狀態列 -----
    m_hostEdit = new QLineEdit(QStringLiteral("127.0.0.1"), this);      // 預設連本機測試
    m_hostEdit->setFixedWidth(130);
    m_portSpin = new QSpinBox(this);
    m_portSpin->setRange(1, 65535);
    m_portSpin->setValue(Protocol::kDefaultPort);                       // 預設 Port 45454
    m_nameEdit = new QLineEdit(this);
    m_nameEdit->setPlaceholderText(QStringLiteral("輸入暱稱"));
    m_nameEdit->setFixedWidth(120);
    m_connectBtn = new QPushButton(QStringLiteral("連線"), this);

    m_statusEdit = new QLineEdit(this);
    m_statusEdit->setPlaceholderText(QStringLiteral("個人狀態（如：寫報告中）"));
    m_statusBtn = new QPushButton(QStringLiteral("更新狀態"), this);
    m_miniModeBtn = new QPushButton(QStringLiteral("懸浮迷你窗"), this);
    m_openDownloadDirBtn = new QPushButton(QStringLiteral("下載資料夾"), this);

    auto *topBar = new QHBoxLayout();
    topBar->addWidget(new QLabel(QStringLiteral("IP:"), this));
    topBar->addWidget(m_hostEdit);
    topBar->addWidget(new QLabel(QStringLiteral("Port:"), this));
    topBar->addWidget(m_portSpin);
    topBar->addWidget(new QLabel(QStringLiteral("暱稱:"), this));
    topBar->addWidget(m_nameEdit);
    topBar->addWidget(m_connectBtn);
    topBar->addSpacing(12);
    topBar->addWidget(m_statusEdit, 1);
    topBar->addWidget(m_statusBtn);
    topBar->addWidget(m_openDownloadDirBtn);
    topBar->addWidget(m_miniModeBtn);

    // ----- 左側：聊天訊息與富文字工具列 -----
    m_importantOnlyBtn = new QPushButton(QStringLiteral("只看重點"), this);
    m_importantOnlyBtn->setCheckable(true);                             // 切換式篩選開關
    auto *boldBtn = new QPushButton(QStringLiteral("粗體 **"), this);
    auto *italicBtn = new QPushButton(QStringLiteral("斜體 *"), this);
    auto *markBtn = new QPushButton(QStringLiteral("螢光 =="), this);
    auto *cppBtn = new QPushButton(QStringLiteral("C++ 程式碼"), this);
    auto *pyBtn = new QPushButton(QStringLiteral("Python 程式碼"), this);
    m_typingLabel = new QLabel(this);
    m_typingLabel->setStyleSheet(QStringLiteral("color: #2563eb; font-style: italic;"));

    auto *formatBar = new QHBoxLayout();
    formatBar->addWidget(m_importantOnlyBtn);
    formatBar->addSpacing(8);
    formatBar->addWidget(boldBtn);
    formatBar->addWidget(italicBtn);
    formatBar->addWidget(markBtn);
    formatBar->addWidget(cppBtn);
    formatBar->addWidget(pyBtn);
    formatBar->addStretch(1);
    formatBar->addWidget(m_typingLabel);

    m_chatContainer = new QWidget(this);                                // 訊息卡片捲動容器
    m_chatContainer->setStyleSheet(QStringLiteral("background-color: #f1f5f9;"));
    m_chatLayout = new QVBoxLayout(m_chatContainer);
    m_chatLayout->setContentsMargins(10, 10, 10, 10);
    m_chatLayout->setSpacing(8);
    m_chatLayout->addStretch(1);                                        // 尾端保留彈性空白，新卡片插入在此之前

    m_chatScroll = new QScrollArea(this);
    m_chatScroll->setWidgetResizable(true);                             // 讓卡片寬度自動填滿捲動區
    m_chatScroll->setWidget(m_chatContainer);

    m_inputEdit = new QPlainTextEdit(this);                             // 多行聊天輸入框
    m_inputEdit->setFixedHeight(82);
    m_inputEdit->setPlaceholderText(QStringLiteral("輸入訊息（Enter 送出，Shift+Enter 換行）"));
    m_inputEdit->installEventFilter(this);                              // 攔截 Enter 鍵快速送出

    m_uploadBtn = new QPushButton(QStringLiteral("上傳檔案"), this);
    m_sendBtn = new QPushButton(QStringLiteral("傳送"), this);
    m_sendBtn->setFixedHeight(42);

    auto *inputBtns = new QVBoxLayout();
    inputBtns->addWidget(m_uploadBtn);
    inputBtns->addWidget(m_sendBtn);

    auto *inputRow = new QHBoxLayout();
    inputRow->addWidget(m_inputEdit, 1);
    inputRow->addLayout(inputBtns);

    auto *chatPane = new QWidget(this);
    auto *chatPaneLayout = new QVBoxLayout(chatPane);
    chatPaneLayout->setContentsMargins(0, 0, 0, 0);
    chatPaneLayout->addLayout(formatBar);
    chatPaneLayout->addWidget(m_chatScroll, 1);
    chatPaneLayout->addLayout(inputRow);

    // ----- 右側欄：同步番茄鐘 ＋ 三合一分頁 -----
    auto *pomoGroup = new QGroupBox(QStringLiteral("同步番茄鐘"), this);
    m_pomoPhaseLabel = new QLabel(QStringLiteral("專注中"), pomoGroup);
    m_pomoRoundsLabel = new QLabel(QStringLiteral("已完成：0 輪"), pomoGroup);
    m_pomoTimeLabel = new QLabel(QStringLiteral("25:00"), pomoGroup);
    m_pomoTimeLabel->setStyleSheet(QStringLiteral("font-size: 28px; font-weight: bold; color: #0f172a;"));
    m_pomoStartPauseBtn = new QPushButton(QStringLiteral("開始"), pomoGroup);
    m_pomoResetBtn = new QPushButton(QStringLiteral("重設"), pomoGroup);
    m_pomoSwitchBtn = new QPushButton(QStringLiteral("切換階段"), pomoGroup);
    m_pomoFastBtn = new QPushButton(QStringLiteral("10秒快轉"), pomoGroup);
    m_pomoFastBtn->setCheckable(true);

    auto *pomoHead = new QHBoxLayout();
    pomoHead->addWidget(m_pomoPhaseLabel);
    pomoHead->addStretch(1);
    pomoHead->addWidget(m_pomoRoundsLabel);

    auto *pomoBtns = new QHBoxLayout();
    pomoBtns->addWidget(m_pomoStartPauseBtn);
    pomoBtns->addWidget(m_pomoResetBtn);
    pomoBtns->addWidget(m_pomoSwitchBtn);
    pomoBtns->addWidget(m_pomoFastBtn);

    auto *pomoLayout = new QVBoxLayout(pomoGroup);
    pomoLayout->addLayout(pomoHead);
    pomoLayout->addWidget(m_pomoTimeLabel, 0, Qt::AlignCenter);
    pomoLayout->addLayout(pomoBtns);

    // 分頁 1：全員完成才消失的待辦清單
    m_todoInput = new QLineEdit(this);
    m_todoInput->setPlaceholderText(QStringLiteral("新增群組待辦…"));
    m_todoAddBtn = new QPushButton(QStringLiteral("新增"), this);
    auto *todoAddRow = new QHBoxLayout();
    todoAddRow->addWidget(m_todoInput, 1);
    todoAddRow->addWidget(m_todoAddBtn);

    m_todoContainer = new QWidget(this);
    m_todoLayout = new QVBoxLayout(m_todoContainer);
    m_todoLayout->setContentsMargins(6, 6, 6, 6);
    m_todoLayout->setSpacing(6);
    m_todoLayout->addStretch(1);
    auto *todoScroll = new QScrollArea(this);
    todoScroll->setWidgetResizable(true);
    todoScroll->setWidget(m_todoContainer);

    auto *todoTab = new QWidget(this);
    auto *todoTabLayout = new QVBoxLayout(todoTab);
    todoTabLayout->addLayout(todoAddRow);
    todoTabLayout->addWidget(todoScroll, 1);

    // 分頁 2：共享檔案總覽
    m_fileContainer = new QWidget(this);
    m_fileLayout = new QVBoxLayout(m_fileContainer);
    m_fileLayout->setContentsMargins(6, 6, 6, 6);
    m_fileLayout->setSpacing(6);
    m_fileLayout->addStretch(1);
    auto *fileScroll = new QScrollArea(this);
    fileScroll->setWidgetResizable(true);
    fileScroll->setWidget(m_fileContainer);

    // 分頁 3：在線成員名單
    m_userList = new QListWidget(this);

    m_sideTabs = new QTabWidget(this);
    m_sideTabs->addTab(todoTab, QStringLiteral("待辦 (0)"));
    m_sideTabs->addTab(fileScroll, QStringLiteral("共享檔案"));
    m_sideTabs->addTab(m_userList, QStringLiteral("在線 (0)"));

    auto *sidePane = new QWidget(this);
    auto *sideLayout = new QVBoxLayout(sidePane);
    sideLayout->setContentsMargins(0, 0, 0, 0);
    sideLayout->addWidget(pomoGroup);
    sideLayout->addWidget(m_sideTabs, 1);

    // 中央左右可拖曳分隔
    auto *splitter = new QSplitter(Qt::Horizontal, this);
    splitter->addWidget(chatPane);
    splitter->addWidget(sidePane);
    splitter->setStretchFactor(0, 3);                                   // 聊天區預設佔 3 份寬
    splitter->setStretchFactor(1, 2);                                   // 右側欄預設佔 2 份寬
    sidePane->setMinimumWidth(330);                                     // 避免側欄按鈕被壓窄

    auto *root = new QVBoxLayout(central);
    root->addLayout(topBar);
    root->addWidget(splitter, 1);

    // 排版快捷按鈕事件就地連接
    connect(boldBtn, &QPushButton::clicked, this, [this]() {
        wrapInputSelection(QStringLiteral("**"), QStringLiteral("**"));
    });
    connect(italicBtn, &QPushButton::clicked, this, [this]() {
        wrapInputSelection(QStringLiteral("*"), QStringLiteral("*"));
    });
    connect(markBtn, &QPushButton::clicked, this, [this]() {
        wrapInputSelection(QStringLiteral("=="), QStringLiteral("=="));
    });
    connect(cppBtn, &QPushButton::clicked, this, [this]() {
        QTextCursor cursor = m_inputEdit->textCursor();
        const QString sel = cursor.hasSelection() ? cursor.selectedText()
                                                  : QStringLiteral("// 在此貼上 C++ 程式碼");
        cursor.insertText(QStringLiteral("```cpp\n%1\n```\n").arg(sel));
        m_inputEdit->setFocus();
    });
    connect(pyBtn, &QPushButton::clicked, this, [this]() {
        QTextCursor cursor = m_inputEdit->textCursor();
        const QString sel = cursor.hasSelection()
                                ? cursor.selectedText().replace(QChar::ParagraphSeparator, QLatin1Char('\n'))
                                : QStringLiteral("# 在此貼上 Python 程式碼");
        cursor.insertText(QStringLiteral("```python\n%1\n```\n").arg(sel));
        m_inputEdit->setFocus();
    });
}

void MainWindow::wireSignals()                                          // 集中綁定全部網路與介面信號
{
    connect(m_connectBtn, &QPushButton::clicked, this, &MainWindow::onToggleConnect);
    connect(m_nameEdit, &QLineEdit::returnPressed, this, &MainWindow::onToggleConnect);
    connect(m_statusBtn, &QPushButton::clicked, this, [this]() {
        m_controller->sendStatus(m_statusEdit->text());
    });
    connect(m_statusEdit, &QLineEdit::returnPressed, this, [this]() {
        m_controller->sendStatus(m_statusEdit->text());
    });
    connect(m_openDownloadDirBtn, &QPushButton::clicked, this, [this]() {
        const QString dir = m_controller->downloadDir();
        if (!dir.isEmpty())
            QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
    });
    connect(m_miniModeBtn, &QPushButton::clicked, this, &MainWindow::switchToMiniMode);
    connect(m_miniWindow, &FloatingMiniWindow::restoreRequested, this, &MainWindow::restoreFromMiniMode);
    connect(m_miniWindow, &FloatingMiniWindow::pomodoroToggleRequested, this, [this]() {
        m_controller->controlPomodoro(m_lastPomodoro.running
                                          ? Protocol::PomodoroAction::Pause
                                          : Protocol::PomodoroAction::Start);
    });

    connect(m_importantOnlyBtn, &QPushButton::toggled, this, &MainWindow::applyImportantFilter);
    connect(m_sendBtn, &QPushButton::clicked, this, &MainWindow::sendCurrentMessage);
    connect(m_uploadBtn, &QPushButton::clicked, this, [this]() {        // 選擇本機檔案並選填備註後啟動上傳
        const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("選擇要分享的檔案"));
        if (path.isEmpty())
            return;
        bool ok = false;
        const QString note = QInputDialog::getText(
            this, QStringLiteral("檔案備註"), QStringLiteral("選填：輸入給成員的簡短說明"), QLineEdit::Normal, {}, &ok);
        if (!ok)
            return;
        m_controller->uploadFile(path, note);
    });

    connect(m_inputEdit, &QPlainTextEdit::textChanged, this, [this]() { // 輸入中防抖回報
        if (m_inputEdit->toPlainText().isEmpty()
            && !m_inputEdit->property("imeComposing").toBool()) {
            m_inputEdit->setPlaceholderText(QStringLiteral("輸入訊息（Enter 送出，Shift+Enter 換行）"));
        }
        if (!m_controller->isConnected())
            return;
        const bool hasText = !m_inputEdit->toPlainText().trimmed().isEmpty();
        if (hasText) {
            if (!m_isTypingSent) {
                m_isTypingSent = true;
                m_controller->sendTyping(true);
            }
            m_typingStopTimer->start();                                 // 每次按鍵都延長 2.5 秒
        } else {
            m_typingStopTimer->stop();
            if (m_isTypingSent) {
                m_isTypingSent = false;
                m_controller->sendTyping(false);
            }
        }
    });
    connect(m_typingStopTimer, &QTimer::timeout, this, [this]() {       // 停筆逾時自動解除正在輸入狀態
        if (m_isTypingSent) {
            m_isTypingSent = false;
            m_controller->sendTyping(false);
        }
    });

    // 番茄鐘控制按鈕
    connect(m_pomoStartPauseBtn, &QPushButton::clicked, this, [this]() {
        m_controller->controlPomodoro(m_lastPomodoro.running
                                          ? Protocol::PomodoroAction::Pause
                                          : Protocol::PomodoroAction::Start);
    });
    connect(m_pomoResetBtn, &QPushButton::clicked, this, [this]() {
        m_controller->controlPomodoro(Protocol::PomodoroAction::Reset);
    });
    connect(m_pomoSwitchBtn, &QPushButton::clicked, this, [this]() {
        m_controller->controlPomodoro(Protocol::PomodoroAction::SwitchPhase);
    });
    connect(m_pomoFastBtn, &QPushButton::clicked, this, [this]() {
        m_controller->controlPomodoro(Protocol::PomodoroAction::ToggleDemoFast);
    });

    // 新增待辦
    auto addTodoAction = [this]() {
        const QString text = m_todoInput->text().trimmed();
        if (text.isEmpty())
            return;
        m_controller->addTodo(text);
        m_todoInput->clear();
    };
    connect(m_todoAddBtn, &QPushButton::clicked, this, addTodoAction);
    connect(m_todoInput, &QLineEdit::returnPressed, this, addTodoAction);

    // 網路控制器事件綁定
    connect(m_controller, &ClientController::joined, this, &MainWindow::onJoined);
    connect(m_controller, &ClientController::joinRejected, this, &MainWindow::onJoinRejected);
    connect(m_controller, &ClientController::disconnected, this, &MainWindow::onDisconnected);
    connect(m_controller, &ClientController::connectionError, this, [this](const QString &msg) {
        statusBar()->showMessage(QStringLiteral("連線錯誤：%1").arg(msg), 6000);
    });
    connect(m_controller, &ClientController::userListUpdated, this, &MainWindow::onUserListUpdated);
    connect(m_controller, &ClientController::systemNoticeReceived, this, &MainWindow::appendSystemNotice);
    connect(m_controller, &ClientController::chatMessageReceived, this, &MainWindow::onChatMessageReceived);
    connect(m_controller, &ClientController::bookmarkUpdated, this, &MainWindow::onBookmarkUpdated);
    connect(m_controller, &ClientController::fileAddedOrUpdated, this, &MainWindow::onFileAddedOrUpdated);
    connect(m_controller, &ClientController::fileTransferProgress, this, &MainWindow::onFileTransferProgress);
    connect(m_controller, &ClientController::openImageRequested, this, &MainWindow::onOpenImageRequested);
    connect(m_controller, &ClientController::fileRemindReceived, this, &MainWindow::onFileRemindReceived);
    connect(m_controller, &ClientController::fileError, this, [this](const QString &msg) {
        QMessageBox::warning(this, QStringLiteral("檔案錯誤"), msg);
    });
    connect(m_controller, &ClientController::todoListUpdated, this, &MainWindow::onTodoListUpdated);
    connect(m_controller, &ClientController::pomodoroUpdated, this, &MainWindow::onPomodoroUpdated);
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)           // 攔截聊天輸入框 Enter 鍵
{
    if (watched == m_inputEdit && event->type() == QEvent::InputMethod) {
        auto *ime = static_cast<QInputMethodEvent *>(event);
        const bool hasPreedit = !ime->preeditString().isEmpty();        // 是否有正在組字中的文字
        const bool shouldHide = hasPreedit
                                || !ime->commitString().isEmpty()
                                || !m_inputEdit->toPlainText().isEmpty();
        m_inputEdit->setProperty("imeComposing", hasPreedit);           // 記住目前是否在組字中
        m_inputEdit->setPlaceholderText(
            shouldHide ? QString()
                       : QStringLiteral("輸入訊息（Enter 送出，Shift+Enter 換行）"));
    }
    if (watched == m_inputEdit && event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        if ((ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) &&
            !(ke->modifiers() & Qt::ShiftModifier)) {                   // 純 Enter 送出，Shift+Enter 保留換行
            sendCurrentMessage();
            return true;                                                // 吃掉事件避免多插入一個換行
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::closeEvent(QCloseEvent *event)                         // 關閉主視窗時完整結束應用程式
{
    m_quitting = true;
    for (auto *win : std::as_const(m_annotators)) {                     // 關閉所有開啟中的繪圖視窗
        if (win)
            win->close();
    }
    m_annotators.clear();
    if (m_miniWindow)
        m_miniWindow->close();
    m_controller->disconnectFromServer();                               // 主動禮貌性斷線
    event->accept();
    QApplication::quit();                                               // 明確退出事件迴圈（配合 setQuitOnLastWindowClosed(false)）
}

void MainWindow::onToggleConnect()                                      // 連線／中斷連線切換
{
    if (m_controller->isConnected()) {
        m_controller->disconnectFromServer();
        return;
    }
    clearRoomState();                                                   // 重新連線前先清掉舊場次殘留卡片
    m_controller->connectToServer(m_hostEdit->text(),
                                  static_cast<quint16>(m_portSpin->value()),
                                  m_nameEdit->text());
    statusBar()->showMessage(QStringLiteral("連線中…"));
}

void MainWindow::onJoined(const QString &userName)                      // 成功進入聊天室
{
    setWindowTitle(QStringLiteral("chat - %1").arg(userName));
    setControlsEnabled(true);
    statusBar()->showMessage(QStringLiteral("已連線 ｜ 下載資料夾：%1").arg(m_controller->downloadDir()));
}

void MainWindow::onJoinRejected(const QString &reason)                  // 被伺服器拒絕加入
{
    QMessageBox::warning(this, QStringLiteral("無法加入"), reason);
    setControlsEnabled(false);
    statusBar()->showMessage(reason);
}

void MainWindow::onDisconnected()                                       // 已中斷連線
{
    m_typingStopTimer->stop();
    m_isTypingSent = false;
    setWindowTitle(QStringLiteral("chat - Client"));
    setControlsEnabled(false);
    m_typingLabel->clear();
    statusBar()->showMessage(QStringLiteral("已與伺服器斷線。"));
}

void MainWindow::onUserListUpdated(const QList<Protocol::UserInfo> &users)
{
    m_userList->clear();
    m_userStatuses.clear();                                             // 重建最新在線狀態快取（離線成員會自動移除狀態）
    QStringList typingNames;
    for (const Protocol::UserInfo &u : users) {
        m_userStatuses.insert(u.name, u.statusText.trimmed());          // 記錄每位在線成員目前狀態
        QString line = u.name;
        if (!u.statusText.isEmpty())
            line += QStringLiteral("  [%1]").arg(u.statusText);
        if (u.isTyping) {
            line += QStringLiteral("  （輸入中…）");
            if (u.name != m_controller->userName())
                typingNames.append(u.name);
        }
        m_userList->addItem(line);
    }

    for (ChatCardWidget *card : std::as_const(m_chatCards)) {           // 立即更新所有已出現的聊天卡片標題
        if (card)
            card->setSenderStatus(m_userStatuses.value(card->message().sender));
    }

    m_sideTabs->setTabText(2, QStringLiteral("在線 (%1)").arg(users.size()));
    m_typingLabel->setText(typingNames.isEmpty()
                               ? QString()
                               : QStringLiteral("%1 正在輸入…").arg(typingNames.join(QStringLiteral("、"))));
}


void MainWindow::onChatMessageReceived(const Protocol::ChatMessage &msg) // 渲染新收到或回放的聊天訊息
{
    const bool isSelf = (msg.sender == m_controller->userName());
    auto *card = new ChatCardWidget(msg, isSelf, m_chatContainer);
    card->setSenderStatus(m_userStatuses.value(msg.sender));            // 新訊息與回放卡片直接顯示發送者目前狀態
    connect(card, &ChatCardWidget::bookmarkToggleRequested,
            m_controller, &ClientController::toggleBookmark);

    m_chatCards.insert(msg.msgId, card);                                // 存入索引供書籤同步更新
    m_chatLayout->insertWidget(m_chatLayout->count() - 1, card);        // 插入在末尾 stretch 之前

    if (m_importantOnlyBtn->isChecked())                                // 若開著「只看重點」，即時隱藏非重點
        card->setVisible(MessageFormatter::isImportantMessage(msg));

    if (m_miniWindow->isVisible() && !isSelf) {                         // 若正縮小成迷你窗則累計未讀提示
        ++m_unreadWhileMini;
        m_miniWindow->updateSummary(m_unreadWhileMini, m_pendingTodoCount);
    }
    scrollChatToBottom(isSelf);                                         // 自己發言或已在底部時自動捲底
}

void MainWindow::onBookmarkUpdated(quint32 msgId, bool bookmarked, const QString &byUser) // 書籤狀態同步
{
    if (ChatCardWidget *card = m_chatCards.value(msgId, nullptr)) {
        card->setBookmarked(bookmarked);
        applyImportantFilter();                                         // 取消書籤時可能要立即從重點模式隱藏
    }
    statusBar()->showMessage(
        QStringLiteral("%1 %2了訊息 #%3 的重點書籤")
            .arg(byUser, bookmarked ? QStringLiteral("標記") : QStringLiteral("取消"))
            .arg(msgId),
        4000);
}

void MainWindow::onFileAddedOrUpdated(const Protocol::FileMeta &meta,   // 新增或同步檔案卡片
                                      const QSet<QString> &openedUsers,
                                      const QSet<QString> &targetUsers)
{
    const bool isNew = !m_chatFileCards.contains(meta.fileId);
    if (isNew) {                                                        // 首次收到此檔：聊天區與側欄各放一張卡片
        auto *chatCard = new FileCardWidget(meta, m_controller->userName(), m_chatContainer);
        auto *sideCard = new FileCardWidget(meta, m_controller->userName(), m_fileContainer);
        connect(chatCard, &FileCardWidget::openRequested, m_controller, &ClientController::openFile);
        connect(chatCard, &FileCardWidget::remindRequested, m_controller, &ClientController::remindUnreadFile);
        connect(sideCard, &FileCardWidget::openRequested, m_controller, &ClientController::openFile);
        connect(sideCard, &FileCardWidget::remindRequested, m_controller, &ClientController::remindUnreadFile);

        m_chatFileCards.insert(meta.fileId, chatCard);
        m_sideFileCards.insert(meta.fileId, sideCard);
        m_chatLayout->insertWidget(m_chatLayout->count() - 1, chatCard);
        m_fileLayout->insertWidget(0, sideCard);                        // 側欄最新檔案排在最上面方便找
        scrollChatToBottom(false);
    }

    if (FileCardWidget *c = m_chatFileCards.value(meta.fileId, nullptr))
        c->updateStatus(meta, openedUsers, targetUsers);
    if (FileCardWidget *s = m_sideFileCards.value(meta.fileId, nullptr))
        s->updateStatus(meta, openedUsers, targetUsers);

    const bool selfUnread = (m_controller->userName() != meta.uploader) && // 判斷自己是否尚未點開確認
                            targetUsers.contains(m_controller->userName()) &&
                            !openedUsers.contains(m_controller->userName());
    m_unreadFileFlags.insert(meta.fileId, selfUnread);
    updateFileTabTitle();
}

void MainWindow::onFileTransferProgress(quint32 fileId, int percent, bool isUpload) // 更新進度條
{
    if (FileCardWidget *c = m_chatFileCards.value(fileId, nullptr))
        c->setProgress(percent, isUpload);
    if (FileCardWidget *s = m_sideFileCards.value(fileId, nullptr))
        s->setProgress(percent, isUpload);
}

void MainWindow::onOpenImageRequested(const Protocol::FileMeta &meta, const QString &localPath) // 開啟繪圖視窗
{
    if (ImageAnnotatorWindow *existing = m_annotators.value(meta.fileId, nullptr)) { // 已開啟則直接拉到前景
        existing->raise();
        existing->activateWindow();
        return;
    }

    auto *win = new ImageAnnotatorWindow(meta, localPath, m_controller->downloadDir());
    if (!win->isLoaded()) {                                             // 載圖失敗則釋放並提示
        win->deleteLater();
        QMessageBox::warning(this, QStringLiteral("無法開啟圖片"), QStringLiteral("檔案格式錯誤或已損毀。"));
        return;
    }

    m_annotators.insert(meta.fileId, win);
    connect(win, &ImageAnnotatorWindow::uploadRequested,
            m_controller, &ClientController::uploadFile);               // 標註完直接回傳升版
    connect(win, &QObject::destroyed, this, [this, id = meta.fileId]() {
        m_annotators.remove(id);                                        // 視窗關閉後清理索引
    });
    win->show();
}

void MainWindow::onFileRemindReceived(quint32 fileId,                   // 收到未讀提醒彈窗
                                      const QString &fileName,
                                      quint32 version,
                                      const QString &fromUser)
{
    const QString text = QStringLiteral("%1 提醒你點開確認檔案：%2 (v%3)\n是否現在開啟？")
                             .arg(fromUser, fileName)
                             .arg(version);
    appendSystemNotice(QStringLiteral("%1 提醒你開啟 %2 (v%3)").arg(fromUser, fileName).arg(version));
    const auto btn = QMessageBox::question(
        this, QStringLiteral("未讀檔案提醒"), text, QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
    if (btn == QMessageBox::Yes)
        m_controller->openFile(fileId);                                 // 點「是」立即開檔並送出已讀回報
}

void MainWindow::onTodoListUpdated(const QList<Protocol::TodoItem> &items, // 重建全員待辦清單
                                   const QSet<QString> &onlineUsers,
                                   quint32 justCompletedId)
{
    while (m_todoLayout->count() > 1) {                                 // 移除舊卡片（保留最後一個 stretch）
        QLayoutItem *li = m_todoLayout->takeAt(0);
        if (QWidget *w = li->widget())
            w->deleteLater();
        delete li;
    }

    const QString me = m_controller->userName();
    for (const Protocol::TodoItem &item : items) {
        auto *card = new QFrame(m_todoContainer);
        card->setFrameShape(QFrame::StyledPanel);
        card->setStyleSheet(QStringLiteral("QFrame { background: #ffffff; border: 1px solid #cbd5e1; border-radius: 6px; }"));

        QStringList missing;                                            // 計算尚未按完成的在線成員
        for (const QString &u : std::as_const(onlineUsers)) {
            if (!item.doneUsers.contains(u))
                missing.append(u);
        }
        missing.sort(Qt::CaseInsensitive);

        auto *textLbl = new QLabel(item.text, card);
        textLbl->setWordWrap(true);
        auto *subLbl = new QLabel(
            QStringLiteral("建立：%1 ｜ 進度 %2/%3%4")
                .arg(item.creator)
                .arg(item.doneUsers.size())
                .arg(onlineUsers.size())
                .arg(missing.isEmpty() ? QString() : QStringLiteral(" ｜ 缺：%1").arg(missing.join(QStringLiteral("、")))),
            card);
        subLbl->setWordWrap(true);
        subLbl->setStyleSheet(QStringLiteral("color: #64748b; font-size: 11px; border: none;"));
        textLbl->setStyleSheet(QStringLiteral("font-weight: bold; border: none;"));

        const bool iDone = item.doneUsers.contains(me);
        auto *toggleBtn = new QPushButton(iDone ? QStringLiteral("取消完成") : QStringLiteral("完成"), card);
        connect(toggleBtn, &QPushButton::clicked, this, [this, id = item.id, next = !iDone]() {
            m_controller->toggleTodo(id, next);                         // 切換本人完成勾選
        });

        auto *row = new QHBoxLayout(card);
        auto *col = new QVBoxLayout();
        col->addWidget(textLbl);
        col->addWidget(subLbl);
        row->addLayout(col, 1);
        row->addWidget(toggleBtn);
        m_todoLayout->insertWidget(m_todoLayout->count() - 1, card);
    }

    m_pendingTodoCount = items.size();
    m_sideTabs->setTabText(0, QStringLiteral("待辦 (%1)").arg(m_pendingTodoCount));
    m_miniWindow->updateSummary(m_unreadWhileMini, m_pendingTodoCount);

    if (justCompletedId != 0) {                                         // 有待辦剛結案消失時給予底部提示
        appendSystemNotice(QStringLiteral("待辦項目 #%1 已由全員完成並自動移除！").arg(justCompletedId));
        statusBar()->showMessage(QStringLiteral("待辦 #%1 全員達成，已自動結案。").arg(justCompletedId), 5000);
    }
}

void MainWindow::onPomodoroUpdated(const Protocol::PomodoroState &state) // 同步側欄與迷你窗番茄鐘
{
    m_lastPomodoro = state;
    QString phaseText = QStringLiteral("閒置");
    if (state.phase == Protocol::PomodoroPhase::Focus)
        phaseText = QStringLiteral("專注中");
    else if (state.phase == Protocol::PomodoroPhase::Break)
        phaseText = QStringLiteral("休息中");

    m_pomoPhaseLabel->setText(state.demoFastMode ? phaseText + QStringLiteral(" (10秒快轉)") : phaseText);
    m_pomoTimeLabel->setText(formatSeconds(state.remainingSec));
    m_pomoRoundsLabel->setText(QStringLiteral("已完成：%1 輪").arg(state.completedRounds));
    m_pomoStartPauseBtn->setText(state.running ? QStringLiteral("暫停") : QStringLiteral("開始"));
    m_pomoFastBtn->setChecked(state.demoFastMode);

    if (m_miniWindow)
        m_miniWindow->updatePomodoro(state);
}

void MainWindow::setControlsEnabled(bool connected)                     // 依連線狀態批次啟用或停用控制項
{
    m_hostEdit->setEnabled(!connected);
    m_portSpin->setEnabled(!connected);
    m_nameEdit->setEnabled(!connected);
    m_connectBtn->setText(connected ? QStringLiteral("中斷連線") : QStringLiteral("連線"));

    m_statusEdit->setEnabled(connected);
    m_statusBtn->setEnabled(connected);
    m_openDownloadDirBtn->setEnabled(connected);
    m_inputEdit->setEnabled(connected);
    m_sendBtn->setEnabled(connected);
    m_uploadBtn->setEnabled(connected);
    m_todoInput->setEnabled(connected);
    m_todoAddBtn->setEnabled(connected);
    m_pomoStartPauseBtn->setEnabled(connected);
    m_pomoResetBtn->setEnabled(connected);
    m_pomoSwitchBtn->setEnabled(connected);
    m_pomoFastBtn->setEnabled(connected);
}

void MainWindow::clearRoomState()                                       // 清空上一場次所有聊天、檔案與待辦卡片
{
    while (m_chatLayout->count() > 1) {
        QLayoutItem *li = m_chatLayout->takeAt(0);
        if (QWidget *w = li->widget())
            w->deleteLater();
        delete li;
    }
    while (m_fileLayout->count() > 1) {
        QLayoutItem *li = m_fileLayout->takeAt(0);
        if (QWidget *w = li->widget())
            w->deleteLater();
        delete li;
    }
    while (m_todoLayout->count() > 1) {
        QLayoutItem *li = m_todoLayout->takeAt(0);
        if (QWidget *w = li->widget())
            w->deleteLater();
        delete li;
    }
    m_chatCards.clear();
    m_userStatuses.clear();                                             // 重新連線前清空舊場次的狀態快取
    m_chatFileCards.clear();
    m_sideFileCards.clear();
    m_unreadFileFlags.clear();
    m_systemNoticeWidgets.clear();
    m_userList->clear();
    m_unreadWhileMini = 0;
    m_pendingTodoCount = 0;
    updateFileTabTitle();
    m_sideTabs->setTabText(0, QStringLiteral("待辦 (0)"));
    m_sideTabs->setTabText(2, QStringLiteral("在線 (0)"));
}

void MainWindow::appendSystemNotice(const QString &text)                // 新增系統公告列
{
    auto *lbl = new QLabel(QStringLiteral("── %1 ──").arg(text), m_chatContainer);
    lbl->setAlignment(Qt::AlignCenter);
    lbl->setWordWrap(true);
    lbl->setStyleSheet(QStringLiteral("color: #64748b; font-size: 12px; padding: 2px;"));
    m_systemNoticeWidgets.append(lbl);
    m_chatLayout->insertWidget(m_chatLayout->count() - 1, lbl);
    if (m_importantOnlyBtn->isChecked())
        lbl->setVisible(false);
    scrollChatToBottom(false);
}

void MainWindow::sendCurrentMessage()                                   // 送出聊天輸入框文字
{
    const QString text = m_inputEdit->toPlainText();
    if (text.trimmed().isEmpty())
        return;

    m_typingStopTimer->stop();
    m_isTypingSent = false;
    m_controller->sendChat(text);
    m_inputEdit->setProperty("imeComposing", false);
    m_inputEdit->clear();
}

void MainWindow::wrapInputSelection(const QString &prefix, const QString &suffix) // 以指定標記包裹選取文字
{
    QTextCursor cursor = m_inputEdit->textCursor();
    if (cursor.hasSelection()) {
        cursor.insertText(prefix + cursor.selectedText() + suffix);
    } else {
        cursor.insertText(prefix + suffix);
        cursor.movePosition(QTextCursor::Left, QTextCursor::MoveAnchor, suffix.size()); // 游標退到標記中間方便直接打字
        m_inputEdit->setTextCursor(cursor);
    }
    m_inputEdit->setFocus();
}

void MainWindow::applyImportantFilter()                                 // 切換「只看重點」顯示狀態
{
    const bool onlyImportant = m_importantOnlyBtn->isChecked();
    for (ChatCardWidget *card : std::as_const(m_chatCards)) {
        if (card)
            card->setVisible(!onlyImportant || MessageFormatter::isImportantMessage(card->message()));
    }
    for (FileCardWidget *fc : std::as_const(m_chatFileCards)) {         // 重點模式隱藏一般檔案與系統通知減少干擾
        if (fc)
            fc->setVisible(!onlyImportant);
    }
    for (QWidget *nw : std::as_const(m_systemNoticeWidgets)) {
        if (nw)
            nw->setVisible(!onlyImportant);
    }
}

void MainWindow::scrollChatToBottom(bool force)                         // 智慧捲動至對話底端
{
    QScrollBar *sb = m_chatScroll->verticalScrollBar();
    const bool nearBottom = (sb->maximum() - sb->value()) < 120;        // 使用者沒往上翻舊訊息時才自動跟到底
    if (!force && !nearBottom)
        return;
    QTimer::singleShot(0, this, [this]() {                              // 等 Qt 完成排版後再設到真正的最大值
        QScrollBar *bar = m_chatScroll->verticalScrollBar();
        bar->setValue(bar->maximum());
    });
}

void MainWindow::updateFileTabTitle()                                   // 更新共享檔案分頁未讀提示
{
    int unreadCount = 0;
    for (bool unread : std::as_const(m_unreadFileFlags)) {
        if (unread)
            ++unreadCount;
    }
    m_sideTabs->setTabText(1, unreadCount > 0
                                  ? QStringLiteral("共享檔案 (%1未讀)").arg(unreadCount)
                                  : QStringLiteral("共享檔案"));
}

void MainWindow::switchToMiniMode()                                     // 切換至懸浮迷你窗
{
    m_unreadWhileMini = 0;
    m_miniWindow->updatePomodoro(m_lastPomodoro);
    m_miniWindow->updateSummary(m_unreadWhileMini, m_pendingTodoCount);
    m_miniWindow->show();
    m_miniWindow->raise();
    hide();                                                             // 隱藏主視窗保持桌面整潔
}

void MainWindow::restoreFromMiniMode()                                  // 由迷你窗切回主視窗
{
    m_miniWindow->hide();
    m_unreadWhileMini = 0;
    show();
    raise();
    activateWindow();
}

QString MainWindow::formatSeconds(quint32 totalSec)                     // 將秒數格式化為 MM:SS
{
    return QStringLiteral("%1:%2")
    .arg(totalSec / 60, 2, 10, QLatin1Char('0'))
        .arg(totalSec % 60, 2, 10, QLatin1Char('0'));
}

int main(int argc, char *argv[])                                        // chat_client 程式進入點
{
    QApplication app(argc, argv);                                       // 初始化 Qt 應用程式物件
    app.setQuitOnLastWindowClosed(false);                               // 切換成 Qt::Tool 迷你窗時避免程式誤判關閉退出
    MainWindow window;                                                  // 建立客戶端主視窗
    window.show();                                                      // 顯示主視窗
    return app.exec();                                                  // 進入 Qt 事件迴圈直到明確呼叫 quit()
}
