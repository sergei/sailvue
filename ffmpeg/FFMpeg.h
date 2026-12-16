#ifndef SAILVUE_FFMPEG_H
#define SAILVUE_FFMPEG_H

#include <string>
#include <array>
#include <ostream>
#include <string>
#include <cstdio>
#include <filesystem>

#include <list>
#include <QImage>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libswscale/swscale.h>
#include <libavutil/opt.h>
}

const int MAX_BATCH_SIZE = 1024*100;

class FfmpegProgressListener {
public:
    virtual bool ffmpegProgress(uint64_t msEncoded) = 0;
};

class FramePool {
private:
    std::vector<AVFrame*> m_frames;
    AVPixelFormat m_format;
    int m_width, m_height;
    std::mutex m_mutex;

public:
    FramePool(int size, AVPixelFormat fmt, int width, int height)
        : m_format(fmt), m_width(width), m_height(height) {
        for (int i = 0; i < size; i++) {
            createFrame();
        }
    }

    AVFrame* getFrame() {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_frames.empty()) {
            return createFrame(false);
        }

        AVFrame* frame = m_frames.back();
        m_frames.pop_back();

        // Ensure frame is writable
        av_frame_make_writable(frame);
        return frame;
    }

    void returnFrame(AVFrame* frame) {
        if (!frame) return;

        std::lock_guard<std::mutex> lock(m_mutex);
        av_frame_unref(frame);
        m_frames.push_back(frame);
    }

    ~FramePool() {
        for (auto frame : m_frames)
            av_frame_free(&frame);
    }

private:
    AVFrame* createFrame(bool addToPool = true) {
        AVFrame* frame = av_frame_alloc();
        if (!frame) return nullptr;

        frame->format = m_format;
        frame->width = m_width;
        frame->height = m_height;

        // Allocate buffer for the frame
        int ret = av_frame_get_buffer(frame, 32);
        if (ret < 0) {
            av_frame_free(&frame);
            return nullptr;
        }

        // Make sure the frame data is writable
        av_frame_make_writable(frame);

        if (addToPool) {
            m_frames.push_back(frame);
            return nullptr;
        }
        return frame;
    }
};

class FFMpeg {
public:
    bool initializeEncoder(const std::string &outputPath, int width, int height, double fps, uint64_t startTimeMs);
    bool encodeFrame(AVFrame* frame);
    bool finalizeEncoding();

    bool copyQImageToAVFrame(const QImage& image, AVFrame* frame);
    bool encodeQImageSequence(const std::vector<QImage>& images, double fps,
                              FfmpegProgressListener& progressListener);
    bool encodeQImageSequence(const std::vector<QImage>& images, double fps,
                              FfmpegProgressListener& progressListener, const std::string& title);

private:
    static void msToTimecode(uint64_t ms, double fps, char* timecodeBuf, size_t bufSize);

    // Private members for direct encoding
    AVFormatContext* m_formatContext = nullptr;
    AVCodecContext* m_codecContext = nullptr;
    AVStream* m_videoStream = nullptr;
    int64_t m_nextPts = 0;


    // Reusable conversion resources
    SwsContext* m_swsCtx = nullptr;
    AVFrame* m_srcFrame = nullptr;
    bool m_initialized = false;
};

#endif //SAILVUE_FFMPEG_H
