#ifndef CLIENT_UI_H                                                     // 標頭檔保護巨集開始，避免重複引入造成編譯錯誤
#define CLIENT_UI_H                                                     // 定義標頭檔保護巨集

#include <QColor>                                                       // 引入顏色類別（繪圖畫筆與介面配色使用）
#include <QHash>                                                        // 引入雜湊表容器，快速以 msgId/fileId/todoId 查找卡片元件
#include <QImage>                                                       // 引入影像類別（雙圖層繪圖：底圖與透明標註層）
#include <QList>                                                        // 引入動態陣列容器（復原堆疊、成員/待辦清單）
#include <QMainWindow>                                                  // 引入主視窗基底類別（支援狀態列與中央元件）
#include <QPoint>                                                       // 引入整數座標類別（懸浮迷你窗拖曳位移計算）
#include <QPointF>                                                      // 引入浮點座標類別（繪圖筆跡與幾何圖形起終點）
#include <QSet>                                                         // 引入集合容器（去重），存放已讀/應讀/在線成員
#include <QString>                                                      // 引入 Qt 字串類別（UTF-16，原生支援中文）
#include <QTextBrowser>                                                 // 引入富文字瀏覽元件（支援 HTML 表格與 C++ 上色區塊）
#include <QWidget>                                                      // 引入一般視窗/元件基底類別
#include "client_core.h"                                                // 引入客戶端核心控制器與排版工具
#include "protocol.h"                                                   // 引入共用封包協定與資料結構

class QLabel;                                                           // 前向宣告：文字標籤元件，加速編譯並降低標頭耦合
class QLineEdit;                                                        // 前向宣告：單行文字輸入框
class QListWidget;                                                      // 前向宣告：列表元件（線上成員名單）
class QPlainTextEdit;                                                   // 前向宣告：多行純文字輸入框（聊天訊息輸入區）
class QProgressBar;                                                     // 前向宣告：進度條元件（檔案上傳/下載百分比）
class QPushButton;                                                      // 前向宣告：按鈕元件
class QScrollArea;                                                      // 前向宣告：捲動區域（承載訊息卡片與待辦清單）
class QSpinBox;                                                         // 前向宣告：數字微調框（通訊埠、畫筆粗細）
class QTabWidget;                                                       // 前向宣告：分頁元件（待辦、檔案、在線成員）
class QTimer;                                                           // 前向宣告：計時器（輸入中防抖動停止回報）
class QVBoxLayout;                                                      // 前向宣告：垂直排版器

// =========================================================================
// AutoFitTextBrowser：依內容自動撐高、不顯示內層捲軸的富文字顯示框
// =========================================================================
class AutoFitTextBrowser : public QTextBrowser                          // 繼承 QTextBrowser 以完整渲染表格與程式碼底色
{
    Q_OBJECT                                                            // 啟用 Qt Signal/Slot 機制

public:
    explicit AutoFitTextBrowser(QWidget *parent = nullptr);             // 建構函式，關閉捲軸並設定自動換行
    void setHtmlContent(const QString &html);                           // 設定 HTML 內容並立即重算最適高度
    QSize sizeHint() const override;                                    // 回傳理想尺寸給外部排版器參考
    QSize minimumSizeHint() const override;                             // 回傳最小尺寸避免卡片被壓扁

protected:
    void resizeEvent(QResizeEvent *event) override;                     // 視窗寬度改變時依新寬度重新折行並調整高度
    void showEvent(QShowEvent *event) override;                         // 元件首度顯示時補算一次正確高度

private:
    void adjustHeightToContent();                                       // 計算文字文件高度並同步鎖定元件高度
};

// =========================================================================
// ChatCardWidget：單筆聊天訊息卡片（含發送者、時間、排版內容與重點書籤按鈕）
// =========================================================================
class ChatCardWidget : public QWidget                                   // 繼承 QWidget 封裝單則訊息介面
{
    Q_OBJECT                                                            // 啟用 Qt Signal/Slot 機制

public:
    explicit ChatCardWidget(const Protocol::ChatMessage &msg,           // 建構函式：傳入訊息資料
                            bool isSelf,                                // 標記是否為自己發送（調整底色與標示）
                            QWidget *parent = nullptr);                 // 指定父元件

    quint32 msgId() const { return m_msg.msgId; }                       // 取得此卡片對應的訊息編號
    const Protocol::ChatMessage &message() const { return m_msg; }      // 取得完整訊息結構（供「只看重點」篩選檢查）
    void setBookmarked(bool bookmarked);                                // 同步更新重點書籤狀態、按鈕圖示與外框樣式
    void setSenderStatus(const QString &statusText);                    // 同步更新發送者狀態
signals:
    void bookmarkToggleRequested(quint32 msgId, bool nextState);        // 使用者點擊書籤按鈕時通知主視窗送出切換請求
private:
    void applyStyle();                                                  // 依「是否為自己」與「是否已加書籤」套用卡片樣式
    void updateHeader();                                                // 統一重繪標題列
    Protocol::ChatMessage m_msg;                                        // 保存此訊息原始資料
    bool m_isSelf = false;                                              // 記錄是否為本人發送
    QString m_senderStatus;                                             // 快取此卡片目前顯示的狀態
    QLabel *m_headerLabel = nullptr;                                    // 保留標題標籤指標供日後更新
    QPushButton *m_bookmarkBtn = nullptr;                               // 右上角重點書籤按鈕（☆／★）
    AutoFitTextBrowser *m_bodyView = nullptr;                           // 渲染 Markdown / C++ 程式碼上色的內容區
};

// =========================================================================
// FileCardWidget：共享檔案卡片（顯示版號、大小、進度條、已開啟 X/Y 與操作按鈕）
// =========================================================================
class FileCardWidget : public QWidget                                   // 繼承 QWidget 封裝共享檔案狀態卡
{
    Q_OBJECT                                                            // 啟用 Qt Signal/Slot 機制

public:
    explicit FileCardWidget(const Protocol::FileMeta &meta,             // 建構函式：傳入檔案中繼資訊
                            const QString &selfUser,                    // 傳入自己暱稱（區分上傳者/已讀者/未讀者）
                            QWidget *parent = nullptr);                 // 指定父元件

    quint32 fileId() const { return m_meta.fileId; }                    // 取得檔案唯一編號
    void updateStatus(const Protocol::FileMeta &meta,                   // 更新中繼資料與已開啟/應開啟名單
                      const QSet<QString> &openedUsers,                 // 已實際點開的成員集合
                      const QSet<QString> &targetUsers);                // 應該點開的成員集合（不含上傳者）
    void setProgress(int percent, bool isUpload);                       // 更新上傳或下載百分比進度條（0~100）

signals:
    void openRequested(quint32 fileId);                                 // 點擊「開啟」按鈕（觸發開檔與回報已讀）
    void remindRequested(quint32 fileId);                               // 點擊「提醒未讀」按鈕（推送通知給未開啟者）

private:
    Protocol::FileMeta m_meta;                                          // 檔案中繼資訊快取
    QString m_selfUser;                                                 // 本機成員暱稱
    QLabel *m_titleLabel = nullptr;                                     // 標題：檔名、版號 vX、檔案大小
    QLabel *m_metaLabel = nullptr;                                      // 上傳者與備註文字標籤
    QLabel *m_ackLabel = nullptr;                                       // 已讀狀態文字（已開啟 X/Y 與未讀名單）
    QProgressBar *m_progressBar = nullptr;                              // 傳輸進度條（平時隱藏，傳輸時顯示）
    QPushButton *m_openBtn = nullptr;                                   // 開啟檔案 / 圖片標註按鈕
    QPushButton *m_remindBtn = nullptr;                                 // 提醒未開啟成員按鈕
};

// =========================================================================
// ImageCanvasWidget：雙圖層繪圖畫布（底圖唯讀、所有筆跡繪製在透明覆蓋層）
// =========================================================================
class ImageCanvasWidget : public QWidget                                // 繼承 QWidget 實作滑鼠看圖與標註繪製
{
    Q_OBJECT                                                            // 啟用 Qt Signal/Slot 機制

public:
    enum class DrawTool {                                               // 繪圖工具列舉
        Pen,                                                            // 自由畫筆
        Circle,                                                         // 空心圓圈 / 橢圓
        Rect,                                                           // 空心矩形框選
        Arrow,                                                          // 指向箭頭
        Eraser                                                          // 透明橡皮擦（只擦除標註層，不傷底圖）
    };

    explicit ImageCanvasWidget(QWidget *parent = nullptr);              // 建構函式

    bool loadImage(const QString &path);                                // 載入底圖並建立同尺寸透明標註圖層
    void setTool(DrawTool tool) { m_tool = tool; }                      // 切換目前繪圖工具
    void setPenColor(const QColor &color) { m_penColor = color; }       // 設定畫筆顏色
    void setPenWidth(int width) { m_penWidth = width; }                 // 設定畫筆粗細（像素）
    void undo();                                                        // 復原上一筆繪圖動作
    void clearOverlay();                                                // 清空全部標註筆跡（保留原始底圖）
    QImage buildFlattenedImage(bool flattenToRgb = false) const;        // 合併底圖與標註層輸出成單張圖片

signals:
    void canvasModified();                                              // 每次畫下或清除標註後通知父視窗（預留擴充）

protected:
    void paintEvent(QPaintEvent *event) override;                       // 繪製底圖、標註層與拖曳中的圖形預覽
    void mousePressEvent(QMouseEvent *event) override;                  // 滑鼠按下：存入復原快照並開始作畫
    void mouseMoveEvent(QMouseEvent *event) override;                   // 滑鼠拖曳：繪製筆跡或更新圖形終點
    void mouseReleaseEvent(QMouseEvent *event) override;                // 滑鼠放開：將幾何圖形正式寫入標註層

private:
    QRect targetRect() const;                                           // 計算底圖等比例置中顯示的矩形區域
    QPointF widgetToImage(const QPointF &pos) const;                    // 將視窗滑鼠座標轉換回原圖像素座標
    void pushUndoSnapshot();                                            // 將當前標註層壓入復原堆疊（限制上限避免吃記憶體）
    void drawShape(QPainter &painter,                                   // 共用繪圖邏輯（預覽與正式落筆完全一致）
                   DrawTool tool,                                       // 使用的幾何工具
                   const QPointF &start,                                // 起點（原圖座標）
                   const QPointF &end) const;                           // 終點（原圖座標）
    void drawArrow(QPainter &painter,                                   // 繪製線身加雙翼箭頭
                   const QPointF &start,                                // 箭尾座標
                   const QPointF &end) const;                           // 箭尖座標

    QImage m_baseImage;                                                 // 第一層：原始底圖（唯讀，橡皮擦不會擦到）
    QImage m_overlay;                                                   // 第二層：透明標註圖層（ARGB32_Premultiplied）
    QList<QImage> m_undoStack;                                          // 復原歷史快照堆疊（最多保留 20 步）

    DrawTool m_tool = DrawTool::Pen;                                    // 目前選中的繪圖工具（預設自由畫筆）
    QColor m_penColor = QColor(235, 59, 59);                            // 預設標註顏色（紅色醒目）
    int m_penWidth = 4;                                                 // 預設畫筆粗細（原圖像素）

    bool m_isDrawing = false;                                           // 是否正在拖曳作畫中
    QPointF m_startPt;                                                  // 落筆起點（原圖座標）
    QPointF m_lastPt;                                                   // 上一個拖曳點（自由畫筆與橡皮擦連續線段用）
    QPointF m_currentPt;                                                // 目前拖曳終點（幾何圖形預覽用）
};

// =========================================================================
// ImageAnnotatorWindow：獨立看圖與標註回傳視窗
// =========================================================================
class ImageAnnotatorWindow : public QWidget                             // 繼承 QWidget 作為獨立頂層工具視窗
{
    Q_OBJECT                                                            // 啟用 Qt Signal/Slot 機制

public:
    explicit ImageAnnotatorWindow(const Protocol::FileMeta &meta,       // 建構函式：傳入原圖片中繼資訊（保留原檔名升版）
                                  const QString &localPath,             // 原圖在本機的完整路徑
                                  const QString &saveDir,               // 回傳暫存圖檔要寫入的資料夾（客戶端下載目錄）
                                  QWidget *parent = nullptr);           // 父元件（頂層獨立視窗通常傳 nullptr）

    bool isLoaded() const { return m_loaded; }                          // 確認圖片是否成功載入

signals:
    void uploadRequested(const QString &localPath,                      // 按下「回傳聊天室」後要求上傳合併後新圖
                         const QString &note,                           // 附帶的標註備註文字
                         const QString &overrideFileName);              // 指定原檔名，讓伺服器自動遞增版號（v1 -> v2）

private:
    void onSaveLocal();                                                 // 將合併圖另存至使用者指定位置
    void onSendBack();                                                  // 合併圖存暫存檔並觸發升版回傳聊天室

    Protocol::FileMeta m_meta;                                          // 原始圖片中繼資料
    QString m_saveDir;                                                  // 暫存匯出目錄
    bool m_loaded = false;                                              // 圖片是否成功載入旗標
    ImageCanvasWidget *m_canvas = nullptr;                              // 雙圖層繪圖畫布元件
    QPushButton *m_colorBtn = nullptr;                                  // 顏色選擇按鈕（顯示當前顏色）
    QColor m_currentColor = QColor(235, 59, 59);                        // 目前畫筆顏色（預設紅色）
    QLineEdit *m_noteEdit = nullptr;                                    // 回傳時附帶的簡短備註輸入框
};

// =========================================================================
// FloatingMiniWindow：置頂可拖曳懸浮迷你窗（同步番茄鐘、未讀提醒、快速切回）
// =========================================================================
class FloatingMiniWindow : public QWidget                               // 繼承 QWidget 實作無邊框置頂小工具
{
    Q_OBJECT                                                            // 啟用 Qt Signal/Slot 機制

public:
    explicit FloatingMiniWindow(QWidget *parent = nullptr);             // 建構函式

    void updatePomodoro(const Protocol::PomodoroState &state);          // 更新番茄鐘階段與倒數秒數顯示
    void updateSummary(int unreadCount, int pendingTodoCount);          // 更新未讀訊息數與待辦剩餘筆數

signals:
    void restoreRequested();                                            // 點擊「回到主視窗」信號
    void pomodoroToggleRequested();                                     // 點擊「開始／暫停」番茄鐘信號

protected:
    void mousePressEvent(QMouseEvent *event) override;                  // 左鍵按下開始拖曳視窗
    void mouseMoveEvent(QMouseEvent *event) override;                   // 左鍵移動更新迷你窗螢幕座標
    void mouseReleaseEvent(QMouseEvent *event) override;                // 放開滑鼠結束拖曳

private:
    bool m_dragging = false;                                            // 是否正在拖曳視窗
    QPoint m_dragOffset;                                                // 滑鼠點擊處相對於視窗左上角的偏移向量
    QLabel *m_phaseLabel = nullptr;                                     // 階段標籤（專注／休息／閒置）
    QLabel *m_timeLabel = nullptr;                                      // 大字倒數時間（MM:SS）
    QLabel *m_summaryLabel = nullptr;                                   // 未讀數與待辦數摘要
    QPushButton *m_toggleBtn = nullptr;                                 // 開始／暫停按鈕
};

// =========================================================================
// MainWindow：客戶端主視窗（連線列、聊天區、檔案、全員待辦、同步番茄鐘）
// =========================================================================
class MainWindow : public QMainWindow                                   // 繼承 QMainWindow 整合全部協作功能
{
    Q_OBJECT                                                            // 啟用 Qt Signal/Slot 機制

public:
    explicit MainWindow(QWidget *parent = nullptr);                     // 建構函式：建立 UI、控制器與信號連接
    ~MainWindow() override;                                             // 解構函式：確保關閉衍生獨立視窗

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;         // 攔截輸入框 Enter（送出）與 Shift+Enter（換行）
    void closeEvent(QCloseEvent *event) override;                       // 關閉主視窗時同步收掉迷你窗與標註視窗並退出

private slots:
    void onToggleConnect();                                             // 連線或中斷伺服器按鈕槽
    void onJoined(const QString &userName);                             // 加入成功：解鎖介面與顯示專屬下載資料夾
    void onJoinRejected(const QString &reason);                         // 加入遭拒：彈窗顯示原因
    void onDisconnected();                                              // 斷線：恢復離線狀態並鎖住操作元件
    void onUserListUpdated(const QList<Protocol::UserInfo> &users);     // 更新線上成員列表與「正在輸入…」提示
    void onChatMessageReceived(const Protocol::ChatMessage &msg);       // 新增聊天卡片（支援自動捲動與未讀計數）
    void onBookmarkUpdated(quint32 msgId, bool bookmarked, const QString &byUser); // 同步書籤狀態並重套重點篩選
    void onFileAddedOrUpdated(const Protocol::FileMeta &meta,           // 新增或刷新檔案卡片（聊天室摘要與分頁清單）
                              const QSet<QString> &openedUsers,
                              const QSet<QString> &targetUsers);
    void onFileTransferProgress(quint32 fileId, int percent, bool isUpload); // 更新檔案進度條百分比
    void onOpenImageRequested(const Protocol::FileMeta &meta, const QString &localPath); // 開啟雙圖層圖片標註視窗
    void onFileRemindReceived(quint32 fileId,                           // 收到未讀檔案提醒彈窗
                              const QString &fileName,
                              quint32 version,
                              const QString &fromUser);
    void onTodoListUpdated(const QList<Protocol::TodoItem> &items,      // 全量重建待辦清單（自動上移並顯示「缺誰」）
                           const QSet<QString> &onlineUsers,
                           quint32 justCompletedId);
    void onPomodoroUpdated(const Protocol::PomodoroState &state);       // 更新側欄與懸浮迷你窗番茄鐘顯示

private:
    void buildUi();                                                     // 組裝主視窗版面配置與所有子元件
    void wireSignals();                                                 // 統一連接 UI 與 ClientController 的 Signal/Slot
    void setControlsEnabled(bool connected);                            // 依連線狀態批次啟用或鎖定操作控制項
    void clearRoomState();                                              // 清空聊天、檔案、待辦與快取（新連線時重置）
    void appendSystemNotice(const QString &text);                       // 在聊天區插入灰色置中系統提示文字
    void sendCurrentMessage();                                          // 送出輸入框文字並重設輸入中計時器
    void wrapInputSelection(const QString &prefix, const QString &suffix); // 工具列快捷包裹 Markdown 標記
    void applyImportantFilter();                                        // 依「只看重點」按鈕切換顯示／隱藏非重點訊息
    void scrollChatToBottom(bool force = false);                        // 智慧捲到底部（靠近底部或本人發言時捲動）
    void updateFileTabTitle();                                          // 更新「共享檔案」分頁標題上的未讀數量
    void switchToMiniMode();                                            // 隱藏主視窗並顯示置頂懸浮迷你窗
    void restoreFromMiniMode();                                         // 隱藏迷你窗並喚回主視窗與清除未讀數
    static QString formatSeconds(quint32 totalSec);                     // 將秒數轉為 MM:SS 格式字串

    ClientController *m_controller = nullptr;                           // 網路通訊與檔案核心控制器
    FloatingMiniWindow *m_miniWindow = nullptr;                         // 懸浮迷你視窗實例
    QHash<quint32, ImageAnnotatorWindow *> m_annotators;                // fileId -> 開啟中的繪圖視窗對照表（防重複開）

    // 連線列元件
    QLineEdit *m_hostEdit = nullptr;                                    // 伺服器 IP 輸入框
    QSpinBox *m_portSpin = nullptr;                                     // 通訊埠輸入框
    QLineEdit *m_nameEdit = nullptr;                                    // 暱稱輸入框
    QPushButton *m_connectBtn = nullptr;                                // 連線／中斷連線按鈕
    QLineEdit *m_statusEdit = nullptr;                                  // 個人自訂狀態輸入框
    QPushButton *m_statusBtn = nullptr;                                 // 更新狀態按鈕
    QPushButton *m_miniModeBtn = nullptr;                               // 切換懸浮迷你窗按鈕
    QPushButton *m_openDownloadDirBtn = nullptr;                        // 開啟個人下載資料夾按鈕

    // 聊天區元件
    QPushButton *m_importantOnlyBtn = nullptr;                          // 「只看重點」篩選開關按鈕
    QLabel *m_typingLabel = nullptr;                                    // 「某某正在輸入…」提示標籤
    QScrollArea *m_chatScroll = nullptr;                                // 聊天訊息捲動區域
    QWidget *m_chatContainer = nullptr;                                 // 捲動區內部容器
    QVBoxLayout *m_chatLayout = nullptr;                                // 垂直卡片排版器（尾端保留 stretch）
    QPlainTextEdit *m_inputEdit = nullptr;                              // 多行訊息輸入框
    QPushButton *m_sendBtn = nullptr;                                   // 傳送訊息按鈕
    QPushButton *m_uploadBtn = nullptr;                                 // 上傳檔案按鈕

    // 側欄：同步番茄鐘
    QLabel *m_pomoPhaseLabel = nullptr;                                 // 階段標籤（專注中／休息中／閒置）
    QLabel *m_pomoTimeLabel = nullptr;                                  // 倒數時間標籤
    QLabel *m_pomoRoundsLabel = nullptr;                                // 完成輪數標籤
    QPushButton *m_pomoStartPauseBtn = nullptr;                         // 開始／暫停按鈕
    QPushButton *m_pomoResetBtn = nullptr;                              // 重設按鈕
    QPushButton *m_pomoSwitchBtn = nullptr;                             // 手動切換專注／休息按鈕
    QPushButton *m_pomoFastBtn = nullptr;                               // 10 秒快轉展示模式切換按鈕

    // 側欄：分頁區（待辦／檔案／成員）
    QTabWidget *m_sideTabs = nullptr;                                   // 右側分頁容器
    QLineEdit *m_todoInput = nullptr;                                   // 新增待辦輸入框
    QPushButton *m_todoAddBtn = nullptr;                                // 新增待辦按鈕
    QWidget *m_todoContainer = nullptr;                                 // 待辦清單容器
    QVBoxLayout *m_todoLayout = nullptr;                                // 待辦清單排版器
    QWidget *m_fileContainer = nullptr;                                 // 共享檔案分頁容器
    QVBoxLayout *m_fileLayout = nullptr;                                // 共享檔案分頁排版器
    QListWidget *m_userList = nullptr;                                  // 在線成員清單

    // 狀態快取與控制旗標
    QHash<quint32, ChatCardWidget *> m_chatCards;                       // msgId -> 聊天卡片指標（書籤同步更新用）
    QHash<QString, QString> m_userStatuses;                             // 暱稱 -> 目前個人狀態快取
    QHash<quint32, FileCardWidget *> m_chatFileCards;                   // fileId -> 聊天區內的檔案卡片指標
    QHash<quint32, FileCardWidget *> m_sideFileCards;                   // fileId -> 側欄分頁的檔案卡片指標
    QHash<quint32, bool> m_unreadFileFlags;                             // fileId -> 本人是否尚未點開（統計未讀角標）
    QList<QWidget *> m_systemNoticeWidgets;                             // 記錄系統通知列（套用「只看重點」時可隱藏）
    Protocol::PomodoroState m_lastPomodoro;                             // 保存最新番茄鐘狀態（供開始/暫停按鈕切換判定）
    QTimer *m_typingStopTimer = nullptr;                                // 停筆 2.5 秒自動送出「停止輸入」防抖計時器
    bool m_isTypingSent = false;                                        // 記錄是否已通知伺服器「正在輸入」
    int m_unreadWhileMini = 0;                                          // 處於懸浮迷你窗模式期間累積的新訊息數
    int m_pendingTodoCount = 0;                                         // 目前未結案的群組待辦筆數
    bool m_quitting = false;                                            // 是否正在正式關閉程式（區別於切換迷你窗）
};

#endif // CLIENT_UI_H                                                   // 結束標頭檔保護
