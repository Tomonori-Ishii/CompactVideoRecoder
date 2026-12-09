// Linux（X11）の画面取得。プライマリ画面を MIT-SHM（無ければ XGetImage）で取る。
// docs2/platform/linux.md の 2〜3 章。

#include <sys/ipc.h>
#include <sys/shm.h>

#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/extensions/XShm.h>
#include <X11/extensions/Xrandr.h>

#include <unistd.h>

#include <atomic>
#include <cstring>
#include <memory>

#include "platform/platform.hpp"

namespace vr::platform {

namespace {

// X のエラーで既定の処理（プロセスの終了）にしない。取得のエラーは、取得の失敗として扱う（設計 13 章）
std::atomic<unsigned long> gXErrorCount{0};

int onXError(Display*, XErrorEvent*) {
    gXErrorCount.fetch_add(1);
    return 0;
}

void installXErrorHandler() {
    static const bool installed = [] {
        XSetErrorHandler(onXError);
        return true;
    }();
    (void)installed;
}

constexpr const char* kWindowTitle = "Video Recoder";

struct Rect {
    int x;
    int y;
    int w;
    int h;
};

// 出力 out の矩形を求める。有効な出力（CRTC に接続し、寸法がある）なら true。
bool primaryFromOutput(Display* dpy, XRRScreenResources* res, RROutput out, Rect& r) {
    if (out == None) return false;
    XRROutputInfo* oi = XRRGetOutputInfo(dpy, res, out);
    if (!oi) return false;
    bool ok = false;
    if (oi->crtc != None) {
        if (XRRCrtcInfo* ci = XRRGetCrtcInfo(dpy, res, oi->crtc)) {
            r = Rect{ci->x, ci->y, static_cast<int>(ci->width), static_cast<int>(ci->height)};
            ok = r.w > 0 && r.h > 0;
            XRRFreeCrtcInfo(ci);
        }
    }
    XRRFreeOutputInfo(oi);
    return ok;
}

// 録画する画面（基本ディスプレイ）の矩形（RandR）。拡張ディスプレイは含めない。
// 1. OS の基本出力（XRRGetOutputPrimary）が有効なら、その矩形。
// 2. 基本出力が無い・無効なら、位置が (0, 0) の有効な画面。
// 3. それも無ければ X のルート画面の寸法（RandR が使えない環境）。
Rect primaryRect(Display* dpy) {
    const int screen = DefaultScreen(dpy);
    Window root = RootWindow(dpy, screen);
    if (XRRScreenResources* res = XRRGetScreenResourcesCurrent(dpy, root)) {
        if (Rect r{}; primaryFromOutput(dpy, res, XRRGetOutputPrimary(dpy, root), r)) {
            XRRFreeScreenResources(res);
            return r;
        }
        // 基本出力が無い場合は、位置が (0, 0) の有効な画面を使う
        for (int i = 0; i < res->ncrtc; ++i) {
            XRRCrtcInfo* ci = XRRGetCrtcInfo(dpy, res, res->crtcs[i]);
            if (!ci) continue;
            const bool origin = ci->x == 0 && ci->y == 0 && ci->width > 0 && ci->height > 0;
            Rect r{ci->x, ci->y, static_cast<int>(ci->width), static_cast<int>(ci->height)};
            XRRFreeCrtcInfo(ci);
            if (origin) {
                XRRFreeScreenResources(res);
                return r;
            }
        }
        XRRFreeScreenResources(res);
    }
    return Rect{0, 0, DisplayWidth(dpy, screen), DisplayHeight(dpy, screen)};
}

// XImage（24 または 32 bpp、LSB 先頭）を BGRA に詰め直す。
bool convertToBgra(const XImage* img, std::uint8_t* dst, int w, int h) {
    if (!img || img->width < w || img->height < h) return false;
    if (img->byte_order != LSBFirst) return false;
    const int bpp = img->bits_per_pixel;
    if (bpp != 32 && bpp != 24) return false;
    const int step = bpp / 8;
    const auto* base = reinterpret_cast<const std::uint8_t*>(img->data);
    for (int y = 0; y < h; ++y) {
        const std::uint8_t* src = base + static_cast<std::size_t>(y) * img->bytes_per_line;
        std::uint8_t* out = dst + static_cast<std::size_t>(y) * w * 4;
        for (int x = 0; x < w; ++x) {
            const std::uint8_t* p = src + static_cast<std::size_t>(x) * step;
            out[0] = p[0];
            out[1] = p[1];
            out[2] = p[2];
            out[3] = 255;
            out += 4;
        }
    }
    return true;
}

// タイトルが一致する窓を、子を再帰的にたどって探す。
Window findWindowByTitle(Display* dpy, Window w, const char* title) {
    char* name = nullptr;
    if (XFetchName(dpy, w, &name) && name) {
        // 録画中は窓のタイトルに経過時間が付くので、前方一致で探す
        const bool match = std::strncmp(name, title, std::strlen(title)) == 0;
        XFree(name);
        if (match) return w;
    }
    Window root = 0;
    Window parent = 0;
    Window* children = nullptr;
    unsigned int count = 0;
    if (!XQueryTree(dpy, w, &root, &parent, &children, &count)) return 0;
    Window found = 0;
    for (unsigned int i = 0; i < count && found == 0; ++i) {
        found = findWindowByTitle(dpy, children[i], title);
    }
    if (children) XFree(children);
    return found;
}

constexpr long kIconicState = 3;
constexpr long kNormalState = 1;

// WM_STATE を読む。無ければ -1。
long readWmState(Display* dpy, Window w) {
    Atom type = None;
    int format = 0;
    unsigned long n = 0;
    unsigned long after = 0;
    unsigned char* data = nullptr;
    const Atom wmState = XInternAtom(dpy, "WM_STATE", False);
    if (XGetWindowProperty(dpy, w, wmState, 0, 2, False, wmState, &type, &format, &n, &after, &data) != Success) {
        return -1;
    }
    long state = -1;
    if (data && n >= 1 && format == 32) state = static_cast<long>(reinterpret_cast<unsigned long*>(data)[0]);
    if (data) XFree(data);
    return state;
}

// 状態が変わるまで少し待つ（最大 2 秒）。
bool waitForState(Display* dpy, Window w, long want) {
    for (int i = 0; i < 40; ++i) {
        XSync(dpy, False);
        if (readWmState(dpy, w) == want) return true;
        usleep(50000);
    }
    return false;
}

// タスクバーのクリックと同じく、_NET_ACTIVE_WINDOW を窓マネージャーに送って戻す。
void activate(Display* dpy, Window w, int screen) {
    XEvent ev{};
    ev.xclient.type = ClientMessage;
    ev.xclient.window = w;
    ev.xclient.message_type = XInternAtom(dpy, "_NET_ACTIVE_WINDOW", False);
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = 1;   // アプリからの要求
    ev.xclient.data.l[1] = CurrentTime;
    XSendEvent(dpy, RootWindow(dpy, screen), False,
               SubstructureRedirectMask | SubstructureNotifyMask, &ev);
    XFlush(dpy);
}

class LinuxScreenCapture final : public ScreenCapture {
public:
    ~LinuxScreenCapture() override { close(); }

    Result open(DisplayInfo& out) override {
        close();
        dpy_ = XOpenDisplay(nullptr);
        if (!dpy_) return Result::Denied;   // DISPLAY が無い、または Wayland（対象外）
        installXErrorHandler();
        rect_ = primaryRect(dpy_);
        if (XShmQueryExtension(dpy_)) {
            useShm_ = setupShm();
        }
        out.widthPx = rect_.w;
        out.heightPx = rect_.h;
        out.dpiScale = 1.0;
        return Result::Ok;
    }

    Result grab(std::uint8_t* dst, std::size_t bytes, int widthPx, int heightPx) override {
        if (!dpy_ || widthPx != rect_.w || heightPx != rect_.h) return Result::Failed;
        if (bytes < static_cast<std::size_t>(widthPx) * heightPx * 4) return Result::Failed;
        const Window root = DefaultRootWindow(dpy_);

        // X のエラーは非同期に届くため、取得の後で XSync して、この取得のエラーが増えたかを見る
        const unsigned long errorsBefore = gXErrorCount.load();
        if (useShm_ && image_) {
            const bool sent = XShmGetImage(dpy_, root, image_, rect_.x, rect_.y, AllPlanes);
            XSync(dpy_, False);
            if (!sent || gXErrorCount.load() != errorsBefore) return Result::Failed;
            return convertToBgra(image_, dst, widthPx, heightPx) ? Result::Ok : Result::Failed;
        }
        XImage* img = XGetImage(dpy_, root, rect_.x, rect_.y, rect_.w, rect_.h, AllPlanes, ZPixmap);
        XSync(dpy_, False);
        if (!img) return Result::Failed;
        if (gXErrorCount.load() != errorsBefore) {
            XDestroyImage(img);
            return Result::Failed;
        }
        const bool ok = convertToBgra(img, dst, widthPx, heightPx);
        XDestroyImage(img);
        return ok ? Result::Ok : Result::Failed;
    }

    // 録画中は窓を最小化する（タスクバーに残り、クリックで戻せる）。
    // 戻す操作は窓マネージャーが行う。最小化の確認は WM_STATE（IconicState）で行う。
    Result setWindowExcluded(bool excluded) override {
        Display* dpy = XOpenDisplay(nullptr);
        if (!dpy) return Result::Failed;
        const Window found = findWindowByTitle(dpy, DefaultRootWindow(dpy), kWindowTitle);
        if (found == 0) {
            XCloseDisplay(dpy);
            return Result::NotFound;
        }
        // WM_STATE は窓マネージャーが付けたクライアント窓に載る（枠ではない）。
        const int screen = DefaultScreen(dpy);
        Result result = Result::Ok;
        if (excluded) {
            XIconifyWindow(dpy, found, screen);
            XFlush(dpy);
            result = waitForState(dpy, found, kIconicState) ? Result::Ok : Result::Unsupported;
        } else {
            activate(dpy, found, screen);
            result = waitForState(dpy, found, kNormalState) ? Result::Ok : Result::Failed;
        }
        XCloseDisplay(dpy);
        return result;
    }

private:
    bool setupShm() {
        const int screen = DefaultScreen(dpy_);
        image_ = XShmCreateImage(dpy_, DefaultVisual(dpy_, screen), DefaultDepth(dpy_, screen),
                                 ZPixmap, nullptr, &seg_, rect_.w, rect_.h);
        if (!image_) return false;
        const std::size_t size = static_cast<std::size_t>(image_->bytes_per_line) * image_->height;
        seg_.shmid = shmget(IPC_PRIVATE, size, IPC_CREAT | 0600);
        if (seg_.shmid < 0) return fail();
        seg_.shmaddr = static_cast<char*>(shmat(seg_.shmid, nullptr, 0));
        if (seg_.shmaddr == reinterpret_cast<char*>(-1)) {
            seg_.shmaddr = nullptr;
            return fail();
        }
        image_->data = seg_.shmaddr;
        seg_.readOnly = False;
        if (!XShmAttach(dpy_, &seg_)) return fail();
        XSync(dpy_, False);
        // 付けた後は、プロセスが終わると自動で消える。
        shmctl(seg_.shmid, IPC_RMID, nullptr);
        return true;
    }

    bool fail() {
        if (seg_.shmaddr) {
            shmdt(seg_.shmaddr);
            seg_.shmaddr = nullptr;
        }
        if (image_) {
            image_->data = nullptr;
            XDestroyImage(image_);
            image_ = nullptr;
        }
        return false;
    }

    void close() {
        if (!dpy_) return;
        if (useShm_) {
            XShmDetach(dpy_, &seg_);
            XSync(dpy_, False);
        }
        if (image_) {
            image_->data = nullptr;   // 共有メモリは下で解放する
            XDestroyImage(image_);
            image_ = nullptr;
        }
        if (seg_.shmaddr) {
            shmdt(seg_.shmaddr);
            seg_.shmaddr = nullptr;
        }
        useShm_ = false;
        XCloseDisplay(dpy_);
        dpy_ = nullptr;
    }

    Display* dpy_ = nullptr;
    Rect rect_{0, 0, 0, 0};
    bool useShm_ = false;
    XImage* image_ = nullptr;
    XShmSegmentInfo seg_{};
};

}  // namespace

std::unique_ptr<ScreenCapture> createScreenCapture() {
    return std::make_unique<LinuxScreenCapture>();
}

Result cursorScreenPosition(float& x, float& y) {
    // 接続は一度だけ開いて使い回す（毎フレーム開くと遅い）
    static Display* dpy = XOpenDisplay(nullptr);
    if (!dpy) return Result::Failed;
    Window qRoot = 0;
    Window qChild = 0;
    int rootX = 0;
    int rootY = 0;
    int winX = 0;
    int winY = 0;
    unsigned int mask = 0;
    if (!XQueryPointer(dpy, DefaultRootWindow(dpy), &qRoot, &qChild, &rootX, &rootY, &winX, &winY, &mask)) {
        return Result::Failed;
    }
    x = static_cast<float>(rootX);
    y = static_cast<float>(rootY);
    return Result::Ok;
}

Result workArea(int& x, int& y, int& w, int& h) {
    Display* dpy = XOpenDisplay(nullptr);
    if (!dpy) return Result::Failed;
    const Atom prop = XInternAtom(dpy, "_NET_WORKAREA", True);
    if (prop == None) {
        XCloseDisplay(dpy);
        return Result::Unsupported;
    }
    Atom type = 0;
    int format = 0;
    unsigned long count = 0;
    unsigned long after = 0;
    unsigned char* data = nullptr;
    const int status = XGetWindowProperty(dpy, DefaultRootWindow(dpy), prop, 0, 4, False, XA_CARDINAL,
                                          &type, &format, &count, &after, &data);
    Result result = Result::Unsupported;
    if (status == Success && data && format == 32 && count >= 4) {
        const long* v = reinterpret_cast<const long*>(data);
        x = static_cast<int>(v[0]);
        y = static_cast<int>(v[1]);
        w = static_cast<int>(v[2]);
        h = static_cast<int>(v[3]);
        result = Result::Ok;
    }
    if (data) XFree(data);
    XCloseDisplay(dpy);
    return result;
}

}  // namespace vr::platform
