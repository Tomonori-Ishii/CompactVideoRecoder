# ソースコード解説書（処理の流れに沿って）

対象: `src/`（C++17、Linux 版 `feature/linux-recording-pipeline`）。
各セグメントは「コード（抜粋）→ 日本語解説 → English commentary → 該当仕様と引用先」の順に並べる。
コードの抜粋は実物のコピーで、行番号は `ファイル:開始行-終了行` で示す。`（中略）` は省いた部分。

仕様の略記: 設計 = `docs2/design.md`、Linux = `docs2/platform/linux.md`、機能 = `docs2/features.json`（F-xxx）。

---

## 0. 全体の流れ

```
起動 (main)                     src/main.cpp
  └ 掃除スレッド (cleanupRecordings)   src/storage/cleanup.cpp
操作 (Start ボタン)              src/main.cpp → Recorder::start
  ├ 映像スレッド videoLoop       src/app/recorder.cpp
  │   画面取得 → 縮小 → 同一判定 → H.264 → セグメント書き込み
  ├ 音声スレッド audioLoop       src/app/recorder.cpp
  │   マイク・スピーカー → 混合 → Opus → セグメント書き込み
  └ 監視（音声スレッド内）        checkMic / checkSpeakerSwitch
停止 (Stop ボタン / 自動停止)     Recorder::stop（停止スレッド）
  └ 符号化器の flush → 空き容量判定 → muxToMp4 → rename → state.json "saved"
```

English: The app has a UI thread (`main`), a video thread and an audio thread that run during a recording, and a stop thread that builds the MP4 after recording. Data goes from the capture sources to intermediate segment files (`seg-NNNN.bin`); the MP4 is created only when the recording is stopped.

---

## セグメント 1: 起動と窓（main）

**コード** `src/main.cpp:61-70`、`src/main.cpp:90-105`

```cpp
int main() {
#if defined(__linux__)
    setenv("LIBGL_ALWAYS_SOFTWARE", "1", 1);
#endif
    // ALWAYS_RUN: 最小化中もループを止めない（録画中に最小化するため。raylib は既定では止める）
    SetConfigFlags(FLAG_WINDOW_UNDECORATED | FLAG_WINDOW_ALWAYS_RUN);
    SetTraceLogLevel(LOG_WARNING);   // raylib の INFO 行は出さない（stderr は失敗の詳細に使う）
    InitWindow(vr::config::kWindowWidth, vr::config::kWindowHeight, vr::text::kAppTitle);
    ...
    // 起動時の掃除（別スレッド。終わるまで「開始」は無効）
    ...
        cleanupThread = std::thread([&]() {
            cleanupResult = vr::cleanupRecordings(userDir);
            ...
            cleanupDone = true;
        });
```

**日本語解説**
- Linux では描画を CPU だけで行うため、OpenGL の初期化より前に `LIBGL_ALWAYS_SOFTWARE` を設定する。Mesa は初期化時にこの変数を読む。
- 窓は枠なし（UNDECORATED）で、最小化中もループを止めない（ALWAYS_RUN）。録画中に窓を最小化するための設定である。
- 起動直後に掃除スレッドを立て、終わるまで「開始」ボタンを無効にする（`cleanupDone`）。掃除は前回の中間ファイルを消すための処理である。

**English commentary**
The entry point sets the software OpenGL variable before creating the window, because Mesa reads it during initialization. The window is undecorated and keeps running while minimized (`FLAG_WINDOW_ALWAYS_RUN`), since the recorder minimizes its own window during a recording. A cleanup thread removes leftovers from earlier runs; the Start button stays disabled until it finishes (`cleanupDone`).

**該当仕様**
- 設計 2.6 章（窓）、設計 12 章（起動時の掃除: 別スレッド、終わるまで「開始」無効）
- Linux 3 章（録画中の窓の除外）
- 機能 F-016（固定サイズ）、F-040（異常終了時の中間ファイル削除）

---

## セグメント 2: 操作と状態遷移（Start ボタン → Recorder::start の呼び出し）

**コード** `src/main.cpp:196-218`

```cpp
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && hit) {
            switch (*hit) {
                case vr::ui::Button::Start:
                    if (en.start && cleanupDone.load() && !waylandSession) {
                        vr::RecordOptions opt;
                        if (!mics.empty()) opt.micId = mics[micIndex % mics.size()].id;
                        recMicName = micLabel(mics, micIndex);
                        opt.useMic = !mics.empty();
                        vr::RecorderError err{};
                        std::string detail;
                        if (recorder.start(opt, err, detail)) {
                            state = vr::nextState(state, vr::RecEvent::Start).value_or(state);
```

**コード** `src/app/state_machine.cpp:5-25`（抜粋）

```cpp
std::optional<RecState> nextState(RecState state, RecEvent event) {
    switch (state) {
        case RecState::Idle:
            if (event == RecEvent::Start) return RecState::Recording;
            return std::nullopt;
        case RecState::Recording:
            if (event == RecEvent::Pause) return RecState::Paused;
            if (event == RecEvent::Stop) return RecState::Stopping;
            return std::nullopt;
        ...
```

**日本語解説**
- ボタンの押下は UI スレッドで処理する。開始できるのは、ボタンが有効（`en.start`）で、掃除が終わり、Wayland ではないときだけ。
- 状態の変更は `nextState` に任せる。不正な遷移は `std::nullopt` になり、状態は変わらない。
- 開始に失敗したら `logFailure` で stderr に詳細を出し、下段に文言を出す。

**English commentary**
Button handling runs on the UI thread. A start is accepted only when the button is enabled, the startup cleanup has finished and the session is not Wayland. The state change is delegated to a pure function (`nextState`), which returns no value for an invalid transition, so the state cannot move illegally. Start failures are logged to stderr and shown as a short message.

**該当仕様**
- 設計 4.1 章（状態: IDLE / RECORDING / PAUSED / STOPPING）
- 設計 2.5 章（エラー文言）、設計 13 章（stderr へのログ）
- 機能 F-001（録音を開始）、F-017（開始ボタンの連打防止）

---

## セグメント 3: 録画の開始（Recorder::start）

**コード** `src/app/recorder.cpp:361-390`（抜粋）

```cpp
bool Recorder::start(const RecordOptions& options, RecorderError& err, std::string& detail) {
    Impl& m = *impl_;
    if (m.running) { ... }
    ...
    // 保存先と空き容量（design.md 9、10.1 章）
    if (platform::userDataDir(m.baseDir) != platform::Result::Ok) { ... }
    if (platform::downloadsDir(m.downloads) != platform::Result::Ok) { ... }
    std::uint64_t freeB = 0;
    if (platform::freeBytes(m.baseDir, freeB) != platform::Result::Ok || !canStartRecording(freeB)) {
        err = RecorderError::DiskStart;
        detail = m.baseDir.string();
        return false;
    }
```

**コード** `src/app/recorder.cpp:392-404`（抜粋）

```cpp
    const std::time_t now = std::time(nullptr);
    const std::tm tm = localTime(now);
    char iso[32] = {};
    std::strftime(iso, sizeof iso, "%Y-%m-%dT%H:%M:%S", &tm);
    m.startedAt = iso;   // design.md 10.3: "YYYY-MM-DDTHH:MM:SS"
    m.recDir = m.baseDir / recordingDirName(tm);
    std::error_code ec;
    std::filesystem::create_directories(m.recDir, ec);
```

**コード** `src/app/recorder.cpp:494-503`

```cpp
    m.state = StateInfo{};
    m.state.startedAt = m.startedAt;
    m.state.encoder = m.encoderName;
    m.saveState("recording", std::nullopt);

    m.running = true;
    m.videoThread = std::thread([&m] { m.videoLoop(); });
    m.audioThread = std::thread([&m] { m.audioLoop(); });
    return true;
```

**日本語解説**
1. 保存先（userData と Downloads）を決め、空き容量が 6 GiB 以上あるか確かめる。足りなければ録画を始めない。
2. 録画フォルダ `recording-YYYYMMDD_HHMMSS/` を作る。中の `state.json` は、開始時刻とともに `recording` で書く。
3. 画面、符号化器、マイク、スピーカーを順に開く（セグメント 4〜9 で詳しく扱う）。
4. 最後に映像と音声の 2 本のスレッドを起動する。停止の要求はこの後で `stop` が出す。

**English commentary**
`start` checks the disk on the user-data volume, creates a per-recording directory named after the start time, opens the capture and encoders, and writes an initial `state.json` marked `recording`. Only after every resource is open are the video and audio threads started. If any step fails, `start` returns an error and nothing keeps running.

**該当仕様**
- 設計 9 章（録画の開始前: 空き ≥ 6 GiB）、設計 10.1 章（フォルダの配置）、設計 10.3 章（state.json）
- 設計 14 章（定数 `DISK_START_MIN_BYTES` など）
- 機能 F-035（空き容量の確認）、F-021（画面を録画する）

---

## セグメント 4: 映像スレッド（周期と fps の段階）

**コード** `src/app/recorder.cpp:98-131`（抜粋）

```cpp
void Recorder::Impl::videoLoop() {
    ...
    const bool omitDuplicates = video::parseAvcC(h264->extradata(), ps);
    RepeatDetector repeats;
    std::int64_t lastKeyTick = -config::kIdrIntervalTicks;   // 直前の I フレームの時刻（最初のフレームは必ず I）

    std::int64_t tick = 0;                    // 次のフレームの時刻（config::kTickRate の単位）
    std::uint64_t frameCount = 0;             // 符号化したフレームの数
    int level = 0;                            // fps の段（pacing::kFpsLevels の番号）
    int fps = pacing::kFpsLevels[level];
    int step = pacing::frameStepTicks(fps);
    auto period = std::chrono::microseconds(1000000 / fps);
    ...
    while (!stopRequested.load()) {
        next += period;
        // 遅れた周期は取り戻さない（続けて取らない）。過ぎた時刻は飛ばし、次の時刻に 1 回だけ取る（設計 6.1 章）
        const auto late = Clock::now();
        while (next <= late) next += period;
        std::this_thread::sleep_until(next);
        if (paused.load()) {
            cpuSampleAt = Clock::now();   // 一時停止中の CPU は数えない
            ...
            continue;
        }
```

**コード** `src/app/recorder.cpp:138-159`（CPU 監視による段の変更、抜粋）

```cpp
        if (cpuOk && now - cpuSampleAt >= std::chrono::seconds(1)) {
            ...
                const double percent = pacing::cpuPercent(cpuNow - cpuLast, wall, cores);
                const int nextLv = pacing::nextLevel(level, percent);
                if (nextLv != level) {
                    level = nextLv;
                    fps = pacing::kFpsLevels[level];
                    step = pacing::frameStepTicks(fps);
                    period = std::chrono::microseconds(1000000 / fps);
                    fpsNow = fps;
                    std::lock_guard<std::mutex> lock(stateMu);
                    state.fpsChanges.emplace_back(tick, fps);   // 変えた時刻と、新しい fps を記録する
                }
```

**日本語解説**
- フレームの時刻は壁時計ではなく `tick`（1/40 秒単位）で数える。10fps の 1 フレームは 4 単位である。
- 周期が遅れたときは、遅れを取り戻すために連続して取らず、過ぎた周期を捨てて次の時刻に 1 回だけ取る。
- 1 秒ごとに CPU 使用率を測り、10% を超えたら段を 1 つ下げる（10 → 8 → 5fps）。下げたことは `state.fpsChanges` に「tick と新しい fps」として記録する。段は戻さない。
- 一時停止中は tick も CPU の計測も進めない。

**English commentary**
Frame timing is kept in ticks of 1/40 s, so the timestamp counts only recorded frames and the rate can change without changing the time unit. If a period is missed, the loop skips the lost slots instead of catching up. Every second the process CPU share is compared with a 10 % limit; exceeding it lowers the frame-rate level once (10 → 8 → 5 fps), and the change is written to `fpsChanges`. Paused time is excluded from both timing and CPU sampling.

**該当仕様**
- 設計 5.1 章（時刻の基準）、設計 6.1 章（取得周期と、遅れたときの扱い）
- 設計 6.3 章（CPU 使用率の監視。10% を超えたら 10 → 8 → 5fps）、設計 10.3 章（`fpsChanges`）
- 設計 14 章（`TICK_RATE` = 40）
- 機能 F-023（10fps の CFR）、F-034（フレームレートの扱い: 定数。CPU 段階のみ）

---

## セグメント 5: 画面取得（X11 の grab）

**コード** `src/platform/linux/screen_capture.cpp:203-226`

```cpp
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
```

**コード** `src/platform/linux/screen_capture.cpp:26-32`

```cpp
// X のエラーで既定の処理（プロセスの終了）にしない。取得のエラーは、取得の失敗として扱う（設計 13 章）
std::atomic<unsigned long> gXErrorCount{0};

int onXError(Display*, XErrorEvent*) {
    gXErrorCount.fetch_add(1);
    return 0;
}
```

**日本語解説**
- 取得は X11 の共有メモリ（MIT-SHM）で行い、使えなければ `XGetImage` にする。取得先はプライマリ画面の矩形だけである。
- X のエラーは既定の処理では終了してしまうので、カウントするだけの処理に置き換えている。取得の前後でカウントを比べ、増えていれば「取得失敗」とする。
- 寸法が開始時と違うときは失敗にする（録画中は寸法を変えない前提）。
- 映像スレッドは失敗が続くと（fps × 3 回 = 3 秒）録画を `ERR_CAPTURE_FAILED` で止める（`recorder.cpp:162-168`）。

**English commentary**
The Linux grab reads the primary RandR output through MIT-SHM (falling back to `XGetImage`) and converts the 24/32-bit little-endian pixels to BGRA. X protocol errors arrive asynchronously, so the error handler only counts them and the caller compares the counter before and after the grab. Three seconds of consecutive failures stop the recording with a capture-failure cause.

**該当仕様**
- 設計 7 章（画面取得の枠: 最初の取得の失敗は CAPTURE_DENIED、録画中 3 秒の連続失敗は CAPTURE_FAILED）
- Linux 2 章（画面取得の実装）、設計 6.1 章（取得した画素は BGRA）
- 機能 F-028（プライマリ画面）、F-033（取得失敗の検知）

---

## セグメント 6: 縮小と色変換（Letterbox）

**コード** `src/video/letterbox.cpp:32-47`（抜粋）

```cpp
    // 縦横比を保った最大の大きさ。色差は 2×2 単位なので、偶数に揃える。
    const double sx = static_cast<double>(dstWidth) / srcWidth;
    const double sy = static_cast<double>(dstHeight) / srcHeight;
    const double s = std::min(sx, sy);
    int fw = static_cast<int>(srcWidth * s) & ~1;
    int fh = static_cast<int>(srcHeight * s) & ~1;
    ...
    impl->offX = ((dstWidth - fw) / 2) & ~1;
    impl->offY = ((dstHeight - fh) / 2) & ~1;

    impl->sws = sws_getContext(srcWidth, srcHeight, AV_PIX_FMT_BGRA, fw, fh, AV_PIX_FMT_YUV420P,
                               SWS_BILINEAR, nullptr, nullptr, nullptr);
```

**コード** `src/video/letterbox.cpp:64-79`（抜粋）

```cpp
    // 余白を黒にする。
    std::memset(yPlane, 16, ySize);
    std::memset(uPlane, 128, ySize / 2);

    // 縮小して、中央の位置へ直接書く。
    ...
    const int rows = sws_scale(m.sws, srcData, srcStride, 0, m.srcH, dstData, dstStride);
    return rows == m.fitH;
```

**日本語解説**
- 縦横比を保つ最大の大きさ（`fw`、`fh`）を求め、偶数に揃える（色差が 2×2 単位のため）。中央に寄せるオフセットも偶数にする。
- 出力は 1920×1080 の `yuv420p`。余白は黒（Y=16、U=V=128、リミテッドレンジ）。
- libswscale は縮小と色変換を 1 回で行い、結果を余白の中央へ直接書く。

**English commentary**
Letterboxing keeps the aspect ratio of the captured screen, rounds the fitted size and the offsets to even numbers because 4:2:0 chroma has 2×2 granularity, and fills the margins with limited-range black. libswscale converts BGRA to limited-range YUV 4:2:0 and writes straight into the centred area, so no intermediate buffer is needed.

**該当仕様**
- 設計 6.1 章（縦横比を保ち、余白は黒（Y=16、U=V=128）、`yuv420p`（リミテッドレンジ）、`yuvj420p` は使わない）
- 機能 F-024（H.264 の mp4 形式）

---

## セグメント 7: 同一フレームの判定と符号化（videoLoop の後半、RepeatDetector、H264Encoder）

**コード** `src/app/recorder.cpp:173-211`（抜粋）

```cpp
        if (!sink->selectForFrame(static_cast<std::uint64_t>(tick))) { ... }
        // 前の時刻と同じ画面は符号化せず、印（REPEAT）だけを残す。
        // ただし、前の I フレームから 3 秒以上たったら、同じ画面でも I フレームを作る
        const bool keyDue = tick - lastKeyTick >= config::kIdrIntervalTicks;
        const bool same = omitDuplicates && repeats.isRepeat(yuv);
        if (same && !keyDue) {
            Record rec;
            rec.type = RecordType::Repeat;
            rec.timestamp = tick;
            if (!sink->write(rec)) { ... }
        } else {
            packets.clear();
            if (!h264->encode(yuv.data(), tick, packets, keyDue)) { ... }
            for (auto& p : packets) {
                if (p.keyframe) lastKeyTick = p.pts;
                Record rec;
                rec.type = RecordType::Video;
                rec.flags = p.keyframe ? kFlagKeyframe : 0;
                rec.timestamp = p.pts;
                rec.data = std::move(p.data);
                ...
```

**コード** `src/video/repeat.cpp:7-14`

```cpp
bool RepeatDetector::isRepeat(const std::vector<std::uint8_t>& frame) {
    if (!prev_.empty() && prev_.size() == frame.size() &&
        std::memcmp(prev_.data(), frame.data(), frame.size()) == 0) {
        return true;
    }
    prev_ = frame;
    return false;
}
```

**コード** `src/video/h264_encoder.cpp:131-156`（抜粋）

```cpp
bool H264Encoder::encode(const std::uint8_t* yuv, std::int64_t pts, std::vector<EncodedPacket>& out,
                         bool forceKeyframe) {
    ...
    m.frame->pts = pts;
    m.frame->pict_type = forceKeyframe ? AV_PICTURE_TYPE_I : AV_PICTURE_TYPE_NONE;
    if (avcodec_send_frame(m.ctx.get(), m.frame.get()) < 0) return false;
    m.drain(out);
    return true;
}
```

**日本語解説**
- 同一判定は、縮小後の `yuv420p` 全体を前フレームと `memcmp` で比べる。完全一致のときだけ同じとする。
- 同じ画面なら符号化せず、時刻だけの `REPEAT` 印を書く。多重化のときに P_Skip のスライスを組む（セグメント 15）。
- ただし、前の I フレームから 3 秒以上たっていれば、同じ画面でも符号化して I フレームにする。途中からの再生とシークのためである。
- SPS/PPS が読めない符号化器では `omitDuplicates` が false になり、全フレームを符号化する。
- 符号化は `libx264` で行う（`h264_encoder.cpp:63-67`）。設定は `preset=veryfast`、`tune=zerolatency`、CAVLC、`bframes=0`、ビットレート 3 Mbps（`:99-106`）。

**English commentary**
A frame identical to the previous one is recorded as a zero-length `REPEAT` marker instead of being encoded, which saves encoder CPU. To keep random access possible, an I-frame is forced when three seconds have passed since the last one. If the encoder's parameter sets cannot be read, duplicate omission is disabled and every frame is encoded. The encoder is libx264 only in the current code; hardware candidates are not yet implemented.

**該当仕様**
- 設計 6.2 章（同一フレームの扱い、`RepeatDetector`、SPS/PPS が読めないときは省略しない）
- 設計 6.3 章（GOP: 3 秒ごとの I フレーム、CAVLC、B フレームなし、3 Mbps、`repeat-headers=0`、HW 候補の順）
- 設計 8.4 章（P_Skip の理由と CAVLC の必要性）
- 機能 F-037（同じ画面のフレームは保存しない）、F-036（符号化の HW / CPU。現状は libx264 のみ）

---

## セグメント 8: セグメントへの書き込み（SegmentSink と SegmentWriter）

**コード** `src/record/segment_sink.cpp:39-57`

```cpp
bool SegmentSink::selectForFrame(std::uint64_t tick) {
    std::lock_guard<std::mutex> lock(mu_);
    const auto want = static_cast<std::uint32_t>(tick / static_cast<std::uint64_t>(config::kSegmentTicks) + 1);
    if (current_ && want == currentIndex_) return !failed_;
    return openSegment(want) && !failed_;
}

bool SegmentSink::write(const Record& record) {
    std::lock_guard<std::mutex> lock(mu_);
    if (failed_) return false;
    if (!current_) {
        if (!openSegment(1)) return false;
    }
    if (!current_->write(record)) {
        failed_ = true;
        return false;
    }
    return true;
}
```

**コード** `src/record/segment.cpp:50-64`（レコードの書き込み）

```cpp
bool SegmentWriter::write(const Record& record) {
    std::uint8_t header[kRecordHeaderSize] = {};
    header[0] = static_cast<std::uint8_t>(record.type);
    header[1] = record.flags;
    putU32(header + 4, static_cast<std::uint32_t>(record.data.size()));
    putU64(header + 8, static_cast<std::uint64_t>(record.timestamp));
    out_.write(reinterpret_cast<const char*>(header), kRecordHeaderSize);
    if (!record.data.empty()) {
        out_.write(reinterpret_cast<const char*>(record.data.data()),
                   static_cast<std::streamsize>(record.data.size()));
    }
    ...
```

**日本語解説**
- セグメントの番号は映像の tick から決まる。`tick / 7200 + 1`（3 分ごと）。映像のフレームを書く前に `selectForFrame` で切り替える。
- ファイルは `seg-NNNN.bin`。先頭 16 バイトに `"VRSG"`、バージョン 1、番号を書く。各レコードは 16 バイトのヘッダ（種別、フラグ、長さ、タイムスタンプ）に続けてデータを書く。
- 書き込み失敗は `failed_` に記録し、以後の書き込みを拒否する。停止時に `stopCause = 3`（書き込み失敗）になる。
- 設定（avcC と OpusHead）は、セグメント 1 の先頭へ必ず書く（`openSegment`、`:28-35`）。

**English commentary**
Segments are chosen from the video tick (3 minutes = 7200 ticks), so a segment boundary does not depend on the wall clock. Each file starts with a 16-byte header (`VRSG`, version, index) followed by fixed 16-byte record headers and payloads, all little-endian. The sink latches the first write error and refuses further writes, which the recorder turns into a write-failure stop. The codec configuration records are written at the start of segment 1 only.

**該当仕様**
- 設計 10.1 章（セグメントの区切り: 時刻で決める）、設計 10.2 章（セグメントのバイナリ形式）
- 設計 13 章（`ERR_WRITE_FAILED`）、設計 4.2 章 3 項（書き込み失敗は mp4 を作らない）
- 機能 F-030（3 分単位で一時ファイルへ書き出す）

---

## セグメント 9: 音声スレッド（混合と符号化の周期）

**コード** `src/app/recorder.cpp:296-325`（抜粋）

```cpp
void Recorder::Impl::audioLoop() {
    constexpr std::size_t kSamples = config::kOpusFrameSamples;
    std::vector<float> mic(kSamples), spk(kSamples), out(kSamples);
    ...
    while (!stopRequested.load()) {
        next += period;
        std::this_thread::sleep_until(next);
        ...
        micRing.pop(mic.data(), kSamples);
        speakerRing.pop(spk.data(), kSamples);
        if (speakerRing.overflowed() || micRing.overflowed()) {
            stopCause = 4;
            stopRequested = true;
            break;
        }
        if (paused.load()) continue;   // 一時停止中は入力を捨てる（時刻も進めない）
```

**コード** `src/app/recorder.cpp:327-347`

```cpp
        audio::mixFrame(mic.data(), spk.data(), out.data(), kSamples, muted.load());
        level = audio::rmsDb(out.data(), kSamples);
        packets.clear();
        if (!opus->encode(out.data(), static_cast<int>(kSamples), static_cast<std::int64_t>(sampleIndex), packets)) {
            stopCause = 3;
            stopRequested = true;
            break;
        }
        for (auto& p : packets) {
            Record rec;
            rec.type = RecordType::Audio;
            rec.timestamp = p.pts;
            rec.data = std::move(p.data);
            if (!sink->write(rec)) { ... }
        }
        sampleIndex += kSamples;
```

**コード** `src/audio/mixer.cpp:8-14`、`:16-23`

```cpp
void mixFrame(const float* mic, const float* speaker, float* out, std::size_t n, bool muteMic) {
    for (std::size_t i = 0; i < n; ++i) {
        const float m = muteMic ? 0.0f : mic[i];
        const float s = speaker[i];
        out[i] = std::clamp(m + s, -1.0f, 1.0f);
    }
}
// rmsDb: 20 * log10(rms)、下限 -60 dB
```

**日本語解説**
- 音声は 960 サンプル（20 ms）ごとに処理する。周期は `sleep_until` で一定に保つ。
- マイクとスピーカーのリングバッファから 960 サンプルずつ取り出す。足りない分は 0 で埋まる（`SampleRing::pop`）。
- リングが溢れたら録画を止める（`stopCause = 4`、音声の溢れ）。溢れは、処理が追いつかないことを示すため、音を捨てて続けない。
- 一時停止中は取り出して捨て、`sampleIndex` を増やさない。これで一時停止の時間が音声の時刻に入らない。
- 混合は `clamp(mic × (not muted) + speaker, -1, 1)`。ミュートはマイクだけを 0 にする。
- 音量（dB）は混合後の RMS から求め、画面に出す。

**English commentary**
The audio thread runs a fixed 20 ms cadence. Each iteration pops one frame from each source ring (zero-filled if short), checks for overflow, drops input while paused without advancing the sample index, mixes with clipping, updates the displayed level, and encodes. Mute zeroes only the microphone. An overflow means the consumer fell behind, so the recording is stopped rather than silently losing audio.

**該当仕様**
- 設計 5 章（音声スレッド: 20 ms ごと。リングバッファが溢れたら止めて `ERR_AUDIO_OVERFLOW`）
- 設計 8.1 章（入力とリングバッファ 2 秒分）、設計 8.2 章（混合式、不足時は 0、ミュートの範囲、960 サンプル）
- 設計 8.3 章（`sample_index`、一時停止中は増やさない）
- 設計 2.3 章（音量。混合後の RMS）
- 機能 F-009（一時停止中は音量 0）、F-041（マイクのミュート）、F-008（音量の表示）

---

## セグメント 10: 音声の取得（AudioCapture）と SampleRing

**コード** `src/audio/capture.cpp:29-35`（コールバック）

```cpp
void onData(ma_device* device, void*, const void* input, ma_uint32 frameCount) {
    auto* impl = static_cast<AudioCapture::Impl*>(device->pUserData);
    if (impl && impl->dest && input) {
        impl->dest->push(static_cast<const float*>(input), frameCount);
        impl->lastDataMs = nowMs();
    }
}
```

**コード** `src/audio/sample_ring.hpp:18-39`（抜粋）

```cpp
    void push(const float* data, std::size_t n) {
        std::lock_guard<std::mutex> lock(mu_);
        for (std::size_t i = 0; i < n; ++i) {
            if (count_ == buf_.size()) {
                overflowed_ = true;
                return;
            }
            buf_[(head_ + count_) % buf_.size()] = data[i];
            ++count_;
        }
    }

    std::size_t pop(float* out, std::size_t n) {
        std::lock_guard<std::mutex> lock(mu_);
        const std::size_t take = std::min(n, count_);
        ...
        std::fill(out + take, out + n, 0.0f);
        return take;
    }
```

**日本語解説**
- miniaudio のコールバックは音声の取得スレッドで呼ばれる。ここでは押し込むだけで、重い処理はしない。
- `lastDataMs` に最後にデータが届いた時刻を記録する。マイクの切断判定（セグメント 12）で使う。
- リングバッファは 2 秒分（48000 × 2 サンプル）。マイクとスピーカーは別々に持つ。
- 入りきらない分は捨て、`overflowed_` を立てる。

**English commentary**
The miniaudio callback only pushes samples into a mutex-protected ring of two seconds per source and stamps the arrival time, which the device monitor uses to detect disconnection. When the ring is full, extra samples are discarded and an overflow flag is raised for the audio thread to act on.

**該当仕様**
- 設計 5 章（miniaudio のコールバック。リングバッファは 2 秒分）、設計 8.1 章
- 機能 F-010（マイクを選択）、F-022（映像に音声を含める）

---

## セグメント 11: 音声の符号化（OpusEncoder）

**コード** `src/audio/opus_encoder.cpp:84-94`

```cpp
bool OpusEncoder::encode(const float* samples, int frameSamples, std::int64_t pts,
                         std::vector<EncodedPacket>& out) {
    Impl& m = *impl_;
    if (frameSamples != m.frameSize) return false;
    if (av_frame_make_writable(m.frame.get()) < 0) return false;
    std::memcpy(m.frame->data[0], samples, sizeof(float) * static_cast<std::size_t>(frameSamples));
    m.frame->pts = pts;
    if (avcodec_send_frame(m.ctx.get(), m.frame.get()) < 0) return false;
    m.drain(out);
    return true;
}
```

**コード** `src/audio/opus_encoder.cpp:47-62`（抜粋）

```cpp
    c->sample_rate = sampleRate;
    av_channel_layout_default(&c->ch_layout, 1);
    c->sample_fmt = AV_SAMPLE_FMT_FLT;
    c->time_base = AVRational{1, sampleRate};
    c->bit_rate = bitrate;
    c->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;   // OpusHead を extradata に入れる
```

**日本語解説**
- 48 kHz・モノラル・f32 のまま libopus（libavcodec 経由）へ渡す。ビットレートは 128 kbps。
- 960 サンプル以外は受け付けない（周期と一致させるため）。
- 出力の各パケットは独立に復号できるので、フラグは常に「キーフレーム」とする。
- `OpusHead` は extradata に入り、セグメント 1 の CONFIG 記録として保存される（セグメント 3 の `Recorder::start` で作る）。

**English commentary**
The encoder takes 960-sample float frames at 48 kHz mono and produces Opus packets at 128 kbps. Each Opus packet is independently decodable, so every packet is marked as a keyframe. The `OpusHead` configuration (extradata) is stored once as a CONFIG record for the muxer.

**該当仕様**
- 設計 8.2 章（libopus、960 サンプル、128 kbps、VBR は FFmpeg の既定）
- 設計 10.2 章（CONFIG 種別 2 = OpusHead）、設計 11 章（音声ストリーム: OPUS、48000、1 ch）

---

## セグメント 12: デバイスの監視（マイクの切断、スピーカーの切り替え）

**コード** `src/app/recorder.cpp:235-255`（既定の出力先の切り替え、抜粋）

```cpp
void Recorder::Impl::checkSpeakerSwitch() {
    std::string sink;
    if (platform::defaultSinkName(sink) != platform::Result::Ok) return;
    const std::string monitor = sink + ".monitor";
    if (monitor == speakerDevice) return;

    // 切り替えの前の音は捨てる（先に止めてから空にする）
    if (speaker) speaker->stop();
    speaker.reset();
    speakerRing.clear();
    speakerOk = false;
    speakerDevice.clear();

    int native = 0;
    auto next = audio::AudioCapture::open(monitor, config::kAudioRate, speakerRing, native);
    if (next && next->start()) {
        speaker = std::move(next);
        speakerDevice = monitor;
        speakerOk = true;
    }
}
```

**コード** `src/app/recorder.cpp:259-294`（マイクの切断、抜粋）

```cpp
void Recorder::Impl::checkMic() {
    constexpr std::int64_t kLostMs = 1500;
    if (!micLost.load()) {
        if (mic && mic->msSinceLastData() > kLostMs) {
            mic->stop();
            micLost = true;
        }
        return;
    }
    ...
    if (!present) return;
    mic.reset();
    micRing.clear();
    ...
```

**日本語解説**
- 1 秒ごとに既定の出力先（pactl）を調べる。変わっていれば、古いモニターを止めて新しいモニターを開く。開けなければスピーカーは無しで録る（録画は止めない）。
- マイクは、1.5 秒データが届かなければ切断とみなし、無音のまま録り続ける（画面に「Microphone disconnected」）。戻れば再開し、利用者が別のマイクを選べば、それを開く。

**English commentary**
Every second the audio thread checks the default PulseAudio sink. If it changed, the old monitor is stopped and the new one opened; if that fails, the recording continues with the microphone only. The microphone is treated as disconnected after 1.5 s without data. The recording continues with silence, and the device is reopened when it returns or when the user selects another one.

**該当仕様**
- 設計 8.1 章（スピーカーが取れないときはマイクだけで録り、「Cannot capture the speaker audio」を表示）
- 設計 2.4 章（マイク）、設計 2.5 章（「マイクが切断中（録画は続く）」の表示文言）
- Linux 4 章（スピーカー: 既定の出力先のモニター、録画中に差し替える: O-4 決定）、Linux 5 章（マイク）
- 機能 F-010（マイクを選択）、F-022（映像に音声を含める）

---

## セグメント 13: 空き容量の監視

**コード** `src/app/recorder.cpp:217-230`

```cpp
        // 10 秒ごとに空き容量を確かめる（design.md 9 章）
        if (Clock::now() - lastDiskCheck >= std::chrono::seconds(config::kDiskCheckIntervalS)) {
            lastDiskCheck = Clock::now();
            std::uint64_t freeB = 0;
            if (platform::freeBytes(baseDir, freeB) == platform::Result::Ok &&
                shouldStopForSpace(freeB, sink->bytesWritten())) {
                stopCause = 1;
                stopRequested = true;
            }
        }
        if (tick >= static_cast<std::int64_t>(config::kMaxRecordingSeconds) * config::kTickRate) {
            if (stopCause.load() == 0) stopCause = 5;   // ほかの理由が先に立っていれば、それを残す
            stopRequested = true;   // 上限（2 時間）
        }
```

**コード** `src/storage/disk_policy.cpp:16-26`

```cpp
bool canStartRecording(std::uint64_t freeBytes) {
    return freeBytes >= config::kDiskStartMinBytes;
}

bool shouldStopForSpace(std::uint64_t freeBytes, std::uint64_t intermediateBytes) {
    return freeBytes < saturatingAdd(intermediateBytes, config::kDiskStopMarginBytes);
}

bool canMux(std::uint64_t freeBytes, std::uint64_t intermediateBytes) {
    return freeBytes >= saturatingAdd(intermediateBytes, config::kDiskMuxMarginBytes);
}
```

**日本語解説**
- 空き容量は 10 秒ごとに見る。「空き < 中間データ + 0.5 GiB」なら録画を止める（`stopCause = 1`）。
- 上限 2 時間は、フレームの tick で判定する。ほかの理由で止めていれば、その理由を残す（`if (stopCause == 0)`）。
- 停止の処理は、上限で止まったことを `stoppedAtLimit()`（`stopCause == 5`）で判定し、文言を変える。

**English commentary**
Free space is checked every ten seconds against the size of the intermediate data plus a 0.5 GiB margin. The two-hour limit is measured in ticks and only sets the cause if no other cause is already set. The UI later distinguishes the limit stop by the same cause code.

**該当仕様**
- 設計 9 章（空き容量の 3 つの判定。録画中は 10 秒ごと、停止時は中間データ + 0.2 GiB）
- 設計 14 章（`DISK_CHECK_INTERVAL_S`、`MAX_RECORDING_SECONDS`、`DISK_STOP_MARGIN_BYTES`）、設計 2.5 章（2 時間の上限の文言）
- 機能 F-035（空き容量）、F-029（録画時間の上限 2 時間）、F-039（空き不足の停止）

---

## セグメント 14: 停止（Recorder::stop）

**コード** `src/app/recorder.cpp:515-563`（抜粋）

```cpp
bool Recorder::stop(RecorderError& err, std::string& detail, std::filesystem::path& savedPath) {
    Impl& m = *impl_;
    ...
    m.stopRequested = true;
    if (m.videoThread.joinable()) m.videoThread.join();
    if (m.audioThread.joinable()) m.audioThread.join();
    m.running = false;
    m.saveState("stopping", std::nullopt);

    // 録音を止め、符号化器を流し切る
    if (m.mic) m.mic->stop();
    if (m.speaker) m.speaker->stop();
    std::vector<video::EncodedPacket> packets;
    m.h264->flush(packets);
    ...
    const std::uint64_t intermediate = m.sink->bytesWritten();
    m.sink->close();
    if (m.excludedWindow) m.capture->setWindowExcluded(false);   // 窓を元に戻す
    m.capture.reset();

    const int cause = m.stopCause.load();
    if (cause == 2 || cause == 3 || cause == 4) {
        m.saveState("failed", std::nullopt);
        ...
        return false;
    }
```

**コード** `src/app/recorder.cpp:565-574`（空き容量の確認）

```cpp
    std::uint64_t freeB = 0;
    const bool enoughSpace = platform::freeBytes(m.downloads, freeB) == platform::Result::Ok &&
                             canMux(freeB, intermediate);
    if (cause == 1 || !enoughSpace) {
        m.saveState("stopped-space", std::nullopt);
        err = RecorderError::DiskStopped;
        ...
        return false;
    }
```

**日本語解説**
1. 映像・音声のスレッドを止める（映像を先に、音声を後に join）。
2. 符号化器を flush し、残りのパケットを書く。中間ファイルを閉じる。
3. 窓を元に戻す。
4. 原因（stopCause）が取得失敗・書き込み失敗・音声の溢れなら、mp4 は作らず `failed` にする。
5. 空き容量が mp4 のために足りなければ、`stopped-space` にする。

**English commentary**
Stopping first joins the worker threads, flushes both encoders into the segment sink, closes the sink and restores the window. A recorded fault (capture, write, audio overflow) ends the stop as `failed` with no MP4, and the intermediate files are kept until the next startup cleans them. A disk stop is decided by the cause code or by the Downloads free space check against the intermediate size plus 0.2 GiB.

**該当仕様**
- 設計 4.2 章（停止のシーケンス 1〜4）、設計 5 章（停止の通知、映像スレッドの後に音声スレッド）
- 設計 13 章（`ERR_CAPTURE_FAILED` / `ERR_WRITE_FAILED` / `ERR_AUDIO_OVERFLOW` / `ERR_DISK_STOPPED`）
- 設計 9 章（停止時の空き容量判定）、Linux 3 章（窓の除外の解除）
- 機能 F-019（停止処理の失敗）、F-031（停止時に mp4 を作る）

---

## セグメント 15: mp4 の作成（muxToMp4 とスキップスライス）

**コード** `src/record/mux.cpp:201-227`（抜粋: 映像の時刻と書き出し）

```cpp
    for (const auto& f : files) {
        ...
        while (reader->next(rec)) {
            if (rec.type == RecordType::Repeat) {
                // 同一フレーム: 直前の参照を写す P スライスを組む（設計 8.4 章）
                ...
                rec.type = RecordType::Video;
                rec.flags = 0;
                rec.data = video::makeSkipPicture(
                    params, video::frameNumFor(picIndex, lastIdr, params.log2MaxFrameNum));
                ++picIndex;
            } else if (rec.type == RecordType::Video) {
                ...
                    video::renumberFrames(rec.data, params,
                                          video::frameNumFor(picIndex, lastIdr, params.log2MaxFrameNum));
                    ++picIndex;
            }
            ...
            if (rec.type == RecordType::Video) {
                if (pending) {
                    const std::int64_t step = rec.timestamp - pending->pts;
                    ...
                    if (!emit(pending->data, pending->pts, pending->key, step, true)) return result;
```

**コード** `src/video/skip_slice.cpp:191-216`（P_Skip のスライス、抜粋）

```cpp
std::vector<std::uint8_t> makeSkipPicture(const ParamSets& ps, std::uint32_t frameNum) {
    BitWriter w;
    w.putUe(0);                              // first_mb_in_slice
    w.putUe(5);                              // slice_type（5 = P。すべてのスライスが P）
    w.putUe(0);                              // pic_parameter_set_id
    w.putBits(frameNum, ps.log2MaxFrameNum); // frame_num
    ...
    w.putUe(ps.picSizeInMbs);                // mb_skip_run（全マクロブロックが P_Skip）
    w.trailingBits();
    ...
```

**日本語解説**
- 多重化は、セグメントを番号順に先頭から読む。`REPEAT` の位置には、全マクロブロックが P_Skip の P スライスを組む。これは直前の参照フレームのコピーになる。
- 各ピクチャに `frame_num` を付け直す（IDR は 0）。ピクチャは符号化したものと印の両方を数える。
- フレームの長さは「次のフレームの時刻 − 今の時刻」で決める。最後のフレームは直前の長さを使う。こうすると、fps が変わっても時刻が合う。
- 音声はそのまま書く。どちらも `av_interleaved_write_frame` で、時間基準を mp4 の値へ変換して書く。
- 進み具合は書いた映像フレーム数で報告する（500 ms ごと）。

**English commentary**
The muxer walks the segment files in order, rewrites each `REPEAT` marker as a skip picture that copies the previous reference frame, renumbers `frame_num` across all pictures, and writes each video frame with a duration equal to the gap to the next frame. Audio packets are copied unchanged. Nothing is re-encoded; the only work is packaging.

**該当仕様**
- 設計 11 章（mp4 作成: 再符号化なし、映像と音声の時間基準、フレームの長さ、進み具合）
- 設計 8.4 章（P_Skip の組み立て要件: `slice_type = P`、`mb_skip_run = PicSizeInMbs`、`frame_num` の付け直し、CAVLC）
- 設計 5.1 章（フレームの長さは記録したフレームの合計）、設計 10.2 章（REPEAT の定義）
- 設計 14 章（`TICK_RATE`、`VIDEO_WIDTH` など）

---

## セグメント 16: 停止後の mp4 の確定と状態ファイル

**コード** `src/app/recorder.cpp:576-603`（抜粋）

```cpp
    const std::filesystem::path finalPath = m.downloads / screenFileName(tm);
    const std::filesystem::path partial = finalPath.string() + ".partial";
    m.saveState("stopping", partial.string());
    m.muxProgress = 0.0;
    const auto mux = record::muxToMp4(m.recDir, partial,
                                      [&m](double p) { m.muxProgress = p; }, m.frames.load());
    if (!mux.ok) {
        std::error_code ec;
        std::filesystem::remove(partial, ec);
        m.saveState("failed", std::nullopt);
        ...
    }
    std::error_code ec;
    platform::renameReplace(partial, finalPath, ec);
    ...
    m.saveState("saved", std::nullopt);
    std::filesystem::remove_all(m.recDir, ec);
```

**コード** `src/storage/state_file.cpp:107-125`（書き換えの手順）

```cpp
bool writeStateFile(const std::filesystem::path& dir, const StateInfo& info, std::error_code& ec) {
    const auto target = dir / "state.json";
    const auto tmp = dir / "state.json.tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        ...
        out << toJson(info);
        ...
    }
    std::filesystem::rename(tmp, target, ec);
    return !ec;
}
```

**日本語解説**
- 保存先に `.partial` で書き、成功したら rename で `.mp4` にする。途中で失敗したら `.partial` を消し、中間ファイルは残す。
- `state.json` は、`.tmp` に書いてから rename する。途中で電源が落ちても、古い内容か新しい内容のどちらかが残る。
- 最後に、保存完了の状態を書いてから録画フォルダを消す。

**English commentary**
The MP4 is written to a `.partial` name and renamed only after success. `state.json` uses the same write-then-rename pattern so an interrupted write never leaves a half-written file. The recording folder is removed after `saved` is recorded, so a crash after that point still leaves a consistent state.

**該当仕様**
- 設計 4.2 章（停止のシーケンス 5〜10: `partialPath`、`.partial`、rename、`saved`、一時フォルダの削除）
- 設計 10.3 章（state.json の値と書き換え手順）、設計 11 章（`.partial` の扱い）
- 機能 F-031（mp4 の作成）、F-032（ファイル名）

---

## セグメント 17: 状態ファイルの中身（JSON を自前で書く）

**コード** `src/storage/state_file.cpp:60-84`（抜粋）

```cpp
std::string toJson(const StateInfo& info) {
    std::ostringstream os;
    os << "{\n";
    os << "  \"version\": " << info.version << ",\n";
    os << "  \"state\": \"" << escape(info.state) << "\",\n";
    os << "  \"startedAt\": \"" << escape(info.startedAt) << "\",\n";
    os << "  \"encoder\": \"" << escape(info.encoder) << "\",\n";
    os << "  \"partialPath\": ";
    ...
    os << "  \"fpsChanges\": [";
    ...
```

**日本語解説**
- JSON ライブラリは使わない。キーは決まった 8 つだけなので、自前で書き、同じ方法で読む（設計 10.3）。
- 読み出しは、キー名を探して値を読む簡単なもの。書式が崩れていれば `std::nullopt` を返し、掃除の対象外（読めない → 削除せず、ログに残す）になる。

**English commentary**
The state file is written and parsed by hand, since the schema is fixed and small. A file that cannot be parsed is reported as unreadable rather than deleted during cleanup.

**該当仕様**
- 設計 10.3 章（JSON パーサーは使わない、キーは 8 つに固定）、設計 12 章（読めない状態は削除せず、ログに残す）

---

## セグメント 18: 起動時の掃除（cleanupRecordings）

**コード** `src/storage/cleanup.cpp:13-45`（抜粋）

```cpp
    for (const auto& entry : std::filesystem::directory_iterator(userDir, ec)) {
        if (!entry.is_directory(ec)) continue;
        const std::string name = entry.path().filename().string();
        if (name.rfind("recording-", 0) != 0) continue;

        const auto info = readStateFile(entry.path());
        if (!info) {
            ++result.kept;
            result.log.push_back(std::string(text::kLogStateUnreadable) + ": " + entry.path().string());
            continue;
        }
        const std::string& s = info->state;
        if (s != "saved" && s != "recording" && s != "stopping" && s != "stopped-space" && s != "failed") {
            ...
        }

        // 途中の .partial は、state.json に書かれたものだけを消す（Downloads の他のファイルには触れない）。
        if (info->partialPath && ...) {
            std::error_code pe;
            std::filesystem::remove(*info->partialPath, pe);
        }
        std::error_code re;
        std::filesystem::remove_all(entry.path(), re);
```

**日本語解説**
- 名前が `recording-` で始まるフォルダだけを対象にする。
- `state.json` が読めなければ残す。知らない状態も残す。
- `.partial` は `partialPath` に書かれたものだけを消す（Downloads の他のファイルには触れない）。
- すべての読める状態（`saved` / `recording` / `stopping` / `stopped-space` / `failed`）は、中間ファイルごと削除する。録画は残らない。

**English commentary**
Startup cleanup removes every recording folder whose state is readable and known, along with any `.partial` file named in its state file. Unreadable or unknown folders are kept and logged. Only files the app itself recorded in `partialPath` are removed from Downloads.

**該当仕様**
- 設計 12 章（起動時の掃除: 状態ごとの扱い、`.partial` は `partialPath` に書かれたものだけ）
- 機能 F-040（異常終了の中間ファイルを削除）、F-039（次回起動時に掃除）

---

## セグメント 19: 表示とエラー文言（UI の出し分け）

**コード** `src/app/errors.cpp:13-41`（抜粋）

```cpp
std::string errorMessage(RecorderError error, const std::string& detail) {
    switch (error) {
        case RecorderError::MicDenied:
            return text::kErrMicDenied;
        ...
        case RecorderError::DiskStopped:
            return text::kErrDiskStopped;
        ...
        case RecorderError::Other:
            return text::kErrOtherPrefix + detail;
    }
    return text::kErrOtherPrefix + detail;
}
```

**コード** `src/main.cpp:263-273`（停止の完了の表示、抜粋）

```cpp
            if (stopOk) {
                state = vr::nextState(state, vr::RecEvent::StopFinished).value_or(state);
                message = (recorder.stoppedAtLimit() ? vr::text::kSavedAtLimit : vr::text::kSaved) + savedPath.string();
                messageIsSaved = true;
                ticker.offset = 0.0f;
            } else {
                state = vr::nextState(state, vr::RecEvent::StopFailed).value_or(state);
                logFailure("stop", stopErr, stopDetail);
                message = vr::errorMessage(stopErr, stopDetail);
```

**日本語解説**
- エラーの種別を、画面の文言へ変換する（`errorMessage`）。文言は `strings.hpp` にまとめてある。
- 保存できたときは「Saved: <パス>」、上限で止めたときは「2-hour limit reached. Saved: <パス>」を出す。流すのは保存完了のメッセージだけである。
- 停止の失敗では、stderr に詳細を出し、画面には種別の文言を出す。

**English commentary**
Each error kind maps to one fixed UI string, so the window can show short, consistent messages. The save-complete message is the only one that scrolls; errors are truncated with an ellipsis. Details go to stderr only.

**該当仕様**
- 設計 2.5 章（エラーと保存のメッセージの表）、設計 6.4 章（ティッカーは保存完了だけ）、設計 13 章（分類と stderr のログ）
- 機能 F-012（エラーを画面に表示する）、F-013（保存完了を表示する）、F-018（英語で表示する）

---

## 注記: コードと仕様の相違（この解説を書いた時点）

| 項目 | 仕様 | 実装 | 扱い |
|---|---|---|---|
| 符号化器（設計 6.3 章） | HW 符号化器を候補順に試す | libx264 だけを開く（`h264_encoder.cpp:63-67`） | 機能 F-036 は、HW 候補が未実装のため部分実装。`status.md` に記録済み |
| スキップフレームの実機確認（設計 8.4 章） | 結合テストで確認。実機は未確認 | 結合テストの範囲のみ | 変更なし |
| 結合テストの検査（設計 15.1 章） | 平均フレームレート、ピクセル形式、ビットレート、音声の数 などを検査 | 一部のみ検査 | 保留（`status.md` に記録済み） |

## 検証の範囲

- この解説の行番号と抜粋は、読み込んだ時点のソースから写した。
- 仕様の節番号は `docs2/design.md` の見出しに合わせた。
- 実機での動作は、この文書の対象外である。
