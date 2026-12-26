#include "AudioReader.h"

#include <cmath>
#include <memory>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
}

static constexpr int OUT_RATE = 16000;

// Every STEPth sample of the sound at the rate of the file, after a low pass below the half of the new rate
static std::vector<float> decimate(const std::vector<float> &in, int step) {
    if (step == 1) return in;
    const int half = 16 * step;
    std::vector<double> kernel(2 * half + 1);
    double total = 0;
    for (int i = -half; i <= half; i++) {
        const double x = M_PI * i / step * 0.9;
        kernel[i + half] = (i == 0 ? 1 : std::sin(x) / x) * (0.5 + 0.5 * std::cos(M_PI * i / (half + 1)));
        total += kernel[i + half];
    }
    std::vector<float> out(in.size() / step);
    for (size_t o = 0; o < out.size(); o++) {
        double sum = 0;
        for (int i = -half; i <= half; i++) {
            const auto at = int64_t(o) * step + i;
            if (at >= 0 && at < int64_t(in.size())) sum += in[at] * kernel[i + half];
        }
        out[o] = float(sum / total);
    }
    return out;
}

std::vector<float> AudioReader::read(const std::string &fileName, double fromSec, double durationSec) {
    AVFormatContext *rawFormat = nullptr;
    if (avformat_open_input(&rawFormat, fileName.c_str(), nullptr, nullptr) < 0) return {};
    std::unique_ptr<AVFormatContext, void (*)(AVFormatContext *)> format(rawFormat, [](AVFormatContext *f) { avformat_close_input(&f); });
    if (avformat_find_stream_info(format.get(), nullptr) < 0) return {};
    const AVCodec *codec = nullptr;
    const int index = av_find_best_stream(format.get(), AVMEDIA_TYPE_AUDIO, -1, -1, &codec, 0);
    if (index < 0 || codec == nullptr) return {};
    const AVStream *stream = format->streams[index];
    for (unsigned i = 0; i < format->nb_streams; i++) {
        if (int(i) != index) format->streams[i]->discard = AVDISCARD_ALL;
    }

    std::unique_ptr<AVCodecContext, void (*)(AVCodecContext *)> decoder(avcodec_alloc_context3(codec),
                                                                       [](AVCodecContext *c) { avcodec_free_context(&c); });
    if (!decoder || avcodec_parameters_to_context(decoder.get(), stream->codecpar) < 0 ||
        avcodec_open2(decoder.get(), codec, nullptr) < 0) return {};
    const int rate = stream->codecpar->sample_rate;
    if (rate < OUT_RATE || rate % OUT_RATE != 0) return {};   // Cameras have 48 kHz

    // From a little before: a decoder needs a packet or two to get going
    const double base = av_q2d(stream->time_base);
    const int64_t streamStart = stream->start_time == AV_NOPTS_VALUE ? 0 : stream->start_time;
    const auto seekTo = streamStart + int64_t(std::max(0., fromSec - 0.2) / base);
    if (av_seek_frame(format.get(), index, seekTo, AVSEEK_FLAG_BACKWARD) < 0) return {};

    std::vector<float> sound(size_t(std::llround(durationSec * rate)), 0.f);
    bool any = false, done = false;
    std::unique_ptr<AVPacket, void (*)(AVPacket *)> packet(av_packet_alloc(), [](AVPacket *p) { av_packet_free(&p); });
    std::unique_ptr<AVFrame, void (*)(AVFrame *)> frame(av_frame_alloc(), [](AVFrame *f) { av_frame_free(&f); });
    while (!done && av_read_frame(format.get(), packet.get()) >= 0) {
        if (packet->stream_index == index && avcodec_send_packet(decoder.get(), packet.get()) >= 0) {
            while (avcodec_receive_frame(decoder.get(), frame.get()) >= 0) {
                if (frame->format != AV_SAMPLE_FMT_FLTP || frame->pts == AV_NOPTS_VALUE) continue;   // As AAC decodes
                // Clip time as in the player: from the beginning of the file
                const double at = double(frame->pts) * base - (format->start_time == AV_NOPTS_VALUE ? 0 : double(format->start_time) / AV_TIME_BASE);
                const int64_t first = std::llround((at - fromSec) * rate);
                if (first >= int64_t(sound.size())) {
                    done = true;
                    continue;
                }
                const int channels = decoder->ch_layout.nb_channels;
                for (int i = 0; i < frame->nb_samples; i++) {
                    if (first + i < 0 || first + i >= int64_t(sound.size())) continue;
                    float sum = 0;
                    for (int c = 0; c < channels; c++) sum += reinterpret_cast<const float *>(frame->extended_data[c])[i];
                    sound[first + i] = sum / float(channels);
                    any = true;
                }
            }
        }
        av_packet_unref(packet.get());
    }
    return any ? decimate(sound, rate / OUT_RATE) : std::vector<float>();
}
