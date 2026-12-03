#include "framelesswindow.h"
#include <QApplication>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPushButton>
#include <QPainter>
#include <QShowEvent>
#ifdef Q_OS_LINUX
#include <QMouseEvent>
#include <QWindow>
#endif
#ifdef Q_OS_WIN
#include <windows.h>
#include <windowsx.h>
#endif

namespace {

// 统一使用逻辑像素绘制窗口图标，避免文字字形随字体变化而大小不一。
class WindowControlButton : public QPushButton
{
public:
    enum Action { Minimize, Maximize, Close };
    WindowControlButton(Action action, QWidget *parent) : QPushButton(parent), m_action(action) {}

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QPushButton::paintEvent(event); // 保留 QSS 的悬停、按下和键盘焦点效果。
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.translate(width() / 2.0, height() / 2.0);
        painter.setPen(QPen(Qt::white, 1.25, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        const qreal x = -5;
        const qreal y = -5;
        if (m_action == Minimize) {
            painter.drawLine(QPointF(x, y + 5), QPointF(x + 10, y + 5));
        } else if (m_action == Close) {
            painter.drawLine(QPointF(x, y), QPointF(x + 10, y + 10));
            painter.drawLine(QPointF(x + 10, y), QPointF(x, y + 10));
        } else if (window()->isMaximized()) {
            painter.drawLine(QPointF(x + 3, y + 3), QPointF(x + 3, y));
            painter.drawLine(QPointF(x + 3, y), QPointF(x + 10, y));
            painter.drawLine(QPointF(x + 10, y), QPointF(x + 10, y + 7));
            painter.drawLine(QPointF(x + 10, y + 7), QPointF(x + 7, y + 7));
            painter.drawRect(QRectF(x, y + 3, 7, 7));
        } else {
            painter.drawRect(QRectF(x, y, 10, 10));
        }
    }

private:
    Action m_action;
};

} // namespace

FramelessWindow::FramelessWindow(QWidget *parent) : QWidget(parent)
{
#if defined(Q_OS_LINUX) && QT_VERSION < QT_VERSION_CHECK(5, 15, 0)
    // 旧版 Qt 的 Wayland 后端需要系统标题栏来发起窗口移动。
    if (QApplication::platformName().startsWith(QStringLiteral("wayland")))
        return;
#endif
    setWindowFlags(windowFlags() | Qt::FramelessWindowHint);
}

QFrame *FramelessWindow::createTitleBar()
{
    auto *brand = new QFrame(this);
    m_titleBar = brand;
    brand->setObjectName(QStringLiteral("brandHeader"));
    brand->setFixedHeight(44);
    auto *brandRow = new QHBoxLayout(brand);
    brandRow->setContentsMargins(12, 4, 8, 4);
    brandRow->setSpacing(8);
    auto *logo = new QLabel(brand);
    logo->setPixmap(QIcon(QStringLiteral(":/通信.ico")).pixmap(32, 32));
    brandRow->addWidget(logo);
    auto *brandTitle = new QLabel(QStringLiteral("LinkScope"), brand);
    brandTitle->setObjectName(QStringLiteral("brandTitle"));
    auto *brandSubtitle = new QLabel(QStringLiteral("通信调试助手"), brand);
    brandSubtitle->setObjectName(QStringLiteral("brandSubtitle"));
    auto *separator = new QLabel(QStringLiteral("·"), brand);
    separator->setObjectName(QStringLiteral("brandSeparator"));
    brandRow->addWidget(brandTitle);
    brandRow->addWidget(separator);
    brandRow->addWidget(brandSubtitle);
    brandRow->addStretch();
    auto *badge = new QLabel(QStringLiteral("TCP / UDP / SERIAL"), brand);
    badge->setObjectName(QStringLiteral("brandBadge"));
    brandRow->addWidget(badge);
#ifdef Q_OS_LINUX
    if (!windowFlags().testFlag(Qt::FramelessWindowHint))
        return brand;

    // 品牌文字和图标与标题栏空白区域使用同一套拖动处理。
    for (QLabel *label : {logo, brandTitle, separator, brandSubtitle, badge})
        label->setAttribute(Qt::WA_TransparentForMouseEvents);
    brand->installEventFilter(this);
#endif
    brandRow->addSpacing(12);
    auto *minimize = new WindowControlButton(WindowControlButton::Minimize, brand);
    minimize->setObjectName(QStringLiteral("minimizeWindowButton"));
    minimize->setToolTip(QStringLiteral("最小化"));
    minimize->setAccessibleName(QStringLiteral("最小化"));
    m_maximizeButton = new WindowControlButton(WindowControlButton::Maximize, brand);
    m_maximizeButton->setObjectName(QStringLiteral("maximizeWindowButton"));
    auto *close = new WindowControlButton(WindowControlButton::Close, brand);
    close->setObjectName(QStringLiteral("closeWindowButton"));
    close->setToolTip(QStringLiteral("关闭"));
    close->setAccessibleName(QStringLiteral("关闭"));
    for (QPushButton *button : {static_cast<QPushButton *>(minimize), m_maximizeButton, static_cast<QPushButton *>(close)}) {
        button->setFixedSize(28, 24);
        brandRow->addWidget(button);
    }
    connect(minimize, &QPushButton::clicked, this, &QWidget::showMinimized);
    connect(m_maximizeButton, &QPushButton::clicked, this, [this] {
        isMaximized() ? showNormal() : showMaximized();
    });
    connect(close, &QPushButton::clicked, this, &QWidget::close);
    updateWindowControls();
    return brand;
}

#ifdef Q_OS_LINUX
bool FramelessWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_titleBar) {
        switch (event->type()) {
        case QEvent::MouseButtonPress: {
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (mouse->button() != Qt::LeftButton || isFullScreen())
                break;

            m_draggingWindow = false;
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
            // Wayland 需要在按下时把拖动交给合成器。
            if (windowHandle() && windowHandle()->startSystemMove())
                return true;
#endif
            // X11 也可以直接移动窗口，兼容旧版 Qt 或缺少系统移动支持的窗口管理器。
            if (!isMaximized() && QApplication::platformName() == QStringLiteral("xcb")) {
                m_dragOffset = mouse->globalPos() - pos();
                m_draggingWindow = true;
                return true;
            }
            break;
        }
        case QEvent::MouseMove: {
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (m_draggingWindow && mouse->buttons().testFlag(Qt::LeftButton)) {
                move(mouse->globalPos() - m_dragOffset);
                return true;
            }
            m_draggingWindow = false;
            break;
        }
        case QEvent::MouseButtonRelease:
            if (static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton)
                m_draggingWindow = false;
            break;
        case QEvent::UngrabMouse:
            m_draggingWindow = false;
            break;
        default:
            break;
        }
    }
    return QWidget::eventFilter(watched, event);
}
#endif

void FramelessWindow::updateWindowControls()
{
    if (!m_maximizeButton)
        return;
    const QString action = isMaximized() ? QStringLiteral("还原") : QStringLiteral("最大化");
    m_maximizeButton->update();
    m_maximizeButton->setToolTip(action);
    m_maximizeButton->setAccessibleName(action);
}

void FramelessWindow::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange)
        updateWindowControls();
}

void FramelessWindow::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
#ifdef Q_OS_WIN
    if (QApplication::platformName() == QStringLiteral("windows")) {
        const HWND handle = reinterpret_cast<HWND>(winId());
        const LONG_PTR style = GetWindowLongPtr(handle, GWL_STYLE);
        const LONG_PTR required = WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU;
        if ((style & required) != required) {
            SetWindowLongPtr(handle, GWL_STYLE, style | required);
            SetWindowPos(handle, nullptr, 0, 0, 0, 0,
                SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        }
    }
#endif
}

bool FramelessWindow::nativeEvent(const QByteArray &eventType, void *message, long *result)
{
#ifdef Q_OS_WIN
    auto *msg = static_cast<MSG *>(message);
    if (msg->message == WM_NCCALCSIZE) {
        // 两种参数形式均保留完整客户区，避免重新计算时挤出系统边框。
        *result = 0;
        return true;
    }
    if (msg->message == WM_NCACTIVATE && !IsIconic(msg->hwnd)) {
        // 保留系统激活状态处理，-1 禁止 DefWindowProc 重画原生标题栏和边框。
        *result = static_cast<long>(DefWindowProc(msg->hwnd, msg->message, msg->wParam, -1));
        return true;
    }
    if (msg->message == WM_NCPAINT && !IsIconic(msg->hwnd)) {
        // 标题栏与边缘已由 Qt 绘制，阻止系统覆盖它们。
        *result = 0;
        return true;
    }
    if (msg->message == WM_GETMINMAXINFO) {
        MONITORINFO monitor = {};
        monitor.cbSize = sizeof(monitor);
        if (GetMonitorInfo(MonitorFromWindow(msg->hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) {
            auto *info = reinterpret_cast<MINMAXINFO *>(msg->lParam);
            info->ptMaxPosition.x = monitor.rcWork.left - monitor.rcMonitor.left;
            info->ptMaxPosition.y = monitor.rcWork.top - monitor.rcMonitor.top;
            info->ptMaxSize.x = monitor.rcWork.right - monitor.rcWork.left;
            info->ptMaxSize.y = monitor.rcWork.bottom - monitor.rcWork.top;
            info->ptMinTrackSize.x = qRound(minimumWidth() * devicePixelRatioF());
            info->ptMinTrackSize.y = qRound(minimumHeight() * devicePixelRatioF());
            *result = 0;
            return true;
        }
    }
    if (msg->message == WM_NCHITTEST && m_titleBar) {
        RECT rect;
        if (GetWindowRect(msg->hwnd, &rect)) {
            const int x = GET_X_LPARAM(msg->lParam);
            const int y = GET_Y_LPARAM(msg->lParam);
            const int border = qMax(6, qRound(6 * devicePixelRatioF()));
            const bool left = x < rect.left + border;
            const bool right = x >= rect.right - border;
            const bool top = y < rect.top + border;
            const bool bottom = y >= rect.bottom - border;
            if (!isMaximized() && (left || right || top || bottom)) {
                *result = top ? (left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP)
                    : bottom ? (left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM)
                    : left ? HTLEFT : HTRIGHT;
                return true;
            }
            const QPoint local(qRound((x - rect.left) / devicePixelRatioF()),
                               qRound((y - rect.top) / devicePixelRatioF()));
            QWidget *child = childAt(local);
            if (m_titleBar->geometry().contains(local)
                && !qobject_cast<QPushButton *>(child)) {
                *result = HTCAPTION; // 系统负责拖动、双击最大化、还原拖动和贴边吸附。
                return true;
            }
            *result = HTCLIENT;
            return true;
        }
    }
#endif
    return QWidget::nativeEvent(eventType, message, result);
}

