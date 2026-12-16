#include "FFMpeg.h"
#include <iostream>
#include <sstream>
#include <unistd.h>
#include <csignal>
#include <fstream>
#include <algorithm>

bool FFMpeg::encodeFrame(AVFrame* frame) {
    if (!m_codecContext) {
        std::cerr << "Encoder not initialized" << std::endl;
        return false;
    }

    if (!frame) {
        // For flushing, use avcodec_send_frame directly
        int ret = avcodec_send_frame(m_codecContext, nullptr);
        if (ret < 0) {
            char errBuf[AV_ERROR_MAX_STRING_SIZE];
            av_strerror(ret, errBuf, AV_ERROR_MAX_STRING_SIZE);
            std::cerr << "Error flushing encoder: " << errBuf << std::endl;
            return false;
        }
        return true;
    }

    // Set frame PTS
    frame->pts = m_nextPts++;

    // Send frame to encoder
    int ret = avcodec_send_frame(m_codecContext, frame);
    if (ret < 0) {
        char errBuf[AV_ERROR_MAX_STRING_SIZE];
        av_strerror(ret, errBuf, AV_ERROR_MAX_STRING_SIZE);
        std::cerr << "Error sending frame to encoder: " << errBuf << std::endl;
        return false;
    }

    // Get packets from encoder
    while (true) {
        AVPacket* packet = av_packet_alloc();
        ret = avcodec_receive_packet(m_codecContext, packet);
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
            av_packet_free(&packet);
            break;
        } else if (ret < 0) {
            av_packet_free(&packet);
            char errBuf[AV_ERROR_MAX_STRING_SIZE];
            av_strerror(ret, errBuf, AV_ERROR_MAX_STRING_SIZE);
            std::cerr << "Error receiving packet: " << errBuf << std::endl;
            return false;
        }

        // Rescale packet timestamps
        av_packet_rescale_ts(packet, m_codecContext->time_base, m_videoStream->time_base);
        packet->stream_index = m_videoStream->index;

        // Write packet to file
        ret = av_interleaved_write_frame(m_formatContext, packet);
        av_packet_free(&packet);
        if (ret < 0) {
            char errBuf[AV_ERROR_MAX_STRING_SIZE];
            av_strerror(ret, errBuf, AV_ERROR_MAX_STRING_SIZE);
            std::cerr << "Error writing packet: " << errBuf << std::endl;
            return false;
        }
    }

    return true;
}
bool FFMpeg::finalizeEncoding() {
    if (!m_codecContext || !m_formatContext) {
        std::cerr << "Encoder not initialized" << std::endl;
        return false;
    }

    // Flush the encoder without calling encodeFrame(nullptr)
    int ret = avcodec_send_frame(m_codecContext, nullptr);
    if (ret < 0) {
        char errBuf[AV_ERROR_MAX_STRING_SIZE];
        av_strerror(ret, errBuf, AV_ERROR_MAX_STRING_SIZE);
        std::cerr << "Error flushing encoder: " << errBuf << std::endl;
        return false;
    }

    // Get remaining packets
    while (true) {
        AVPacket* packet = av_packet_alloc();
        ret = avcodec_receive_packet(m_codecContext, packet);
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
            av_packet_free(&packet);
            break;
        } else if (ret < 0) {
            av_packet_free(&packet);
            char errBuf[AV_ERROR_MAX_STRING_SIZE];
            av_strerror(ret, errBuf, AV_ERROR_MAX_STRING_SIZE);
            std::cerr << "Error receiving packet: " << errBuf << std::endl;
            return false;
        }

        // Rescale packet timestamps
        av_packet_rescale_ts(packet, m_codecContext->time_base, m_videoStream->time_base);
        packet->stream_index = m_videoStream->index;

        // Write packet to file
        ret = av_interleaved_write_frame(m_formatContext, packet);
        av_packet_free(&packet);
        if (ret < 0) {
            char errBuf[AV_ERROR_MAX_STRING_SIZE];
            av_strerror(ret, errBuf, AV_ERROR_MAX_STRING_SIZE);
            std::cerr << "Error writing packet: " << errBuf << std::endl;
            return false;
        }
    }

    std::cout << "Dumping format context before finalization:" << std::endl;
    av_dump_format(m_formatContext, 0, "output.mp4", 1);

    // Write trailer
    ret = av_write_trailer(m_formatContext);
    if (ret < 0) {
        std::cerr << "Error writing trailer" << std::endl;
        return false;
    }
  if (ret >= 0) {
    std::cout << "Dumping format context after trailer:" << std::endl;
    av_dump_format(m_formatContext, 0, "output.mp4", 1);
  }


    if (m_formatContext && m_formatContext->pb) {
      avio_flush(m_formatContext->pb);
      std::cout << "File flushed to disk via avio_flush()" << std::endl;
    }

  // Close file
    avio_closep(&m_formatContext->pb);

    std::cout << "Dumping format context after file closed:" << std::endl;
    av_dump_format(m_formatContext, 0, "output_path", 1);

    // Free resources
    avcodec_free_context(&m_codecContext);
    avformat_free_context(m_formatContext);

    m_codecContext = nullptr;
    m_formatContext = nullptr;
  m_videoStream = nullptr;
    m_nextPts = 0;

    return true;
}

bool FFMpeg::copyQImageToAVFrame(const QImage& image, AVFrame* frame) {
    // Check if frame is valid
    if (!frame) return false;

    // For direct BGRA to BGRA copy (no conversion needed)
    if (m_codecContext->pix_fmt == AV_PIX_FMT_BGRA &&
        image.format() == QImage::Format_ARGB32) {

      av_frame_make_writable(frame);

      // Direct copy from QImage to AVFrame
      for (int y = 0; y < image.height(); y++) {
        memcpy(frame->data[0] + y * frame->linesize[0],
               image.constScanLine(y),
               std::min(image.bytesPerLine(), static_cast<qsizetype>(frame->linesize[0])));
      }

      return true;
    }

    // Initialize source frame if needed
    if (!m_initialized) {
        m_srcFrame = av_frame_alloc();
        if (!m_srcFrame) return false;

        m_srcFrame->width = image.width();
        m_srcFrame->height = image.height();
        m_srcFrame->format = AV_PIX_FMT_BGRA;  // QImage::Format_ARGB32 is BGRA in memory

        if (av_frame_get_buffer(m_srcFrame, 32) < 0) {
            av_frame_free(&m_srcFrame);
            m_srcFrame = nullptr;
            return false;
        }

        // Create SwsContext only once
        m_swsCtx = sws_getContext(
                image.width(), image.height(), AV_PIX_FMT_BGRA,
                image.width(), image.height(), m_codecContext->pix_fmt,
                SWS_BICUBIC, nullptr, nullptr, nullptr
        );

        if (!m_swsCtx) {
            av_frame_free(&m_srcFrame);
            m_srcFrame = nullptr;
            return false;
        }

        m_initialized = true;
    }

    // Ensure frame is writable
    av_frame_make_writable(m_srcFrame);

    // Copy data from QImage to source AVFrame
    for (int y = 0; y < image.height(); y++) {
        memcpy(m_srcFrame->data[0] + y * m_srcFrame->linesize[0],
               image.constScanLine(y),
               image.width() * 4);
    }

    // Convert pixel format to the destination frame
    int ret = sws_scale(m_swsCtx, m_srcFrame->data, m_srcFrame->linesize, 0, image.height(),
              frame->data, frame->linesize);

    return ret > 0;
}

bool FFMpeg::encodeQImageSequence(const std::vector<QImage>& images, double fps,
                                 FfmpegProgressListener& progressListener) {
    if (images.empty()) {
        std::cerr << "No images to encode" << std::endl;
        return false;
    }

    std::cout << "Starting encoding of " << images.size() << " frames..." << std::endl;
    auto startTime = std::chrono::high_resolution_clock::now();

    // Set BATCH_SIZE to min of actual batch size and images.size()
    const int BATCH_SIZE = std::min(MAX_BATCH_SIZE, static_cast<int>(images.size()));

    // Create appropriately sized frame pool
    FramePool framePool(BATCH_SIZE, m_codecContext->pix_fmt,
                       images[0].width(), images[0].height());

    for (size_t i = 0; i < images.size(); i += BATCH_SIZE) {
        size_t endIdx = std::min(i + BATCH_SIZE, images.size());
        std::vector<AVFrame*> frames(endIdx - i, nullptr);

        // Convert batch of frames in parallel
        #pragma omp parallel for if(endIdx - i > 4)
        for (size_t j = i; j < endIdx; j++) {
            // Get a frame from the pool
            AVFrame* poolFrame = framePool.getFrame();
            if (!poolFrame) {
                std::cerr << "Failed to get frame from pool for frame " << j << std::endl;
                continue;
            }

            // Copy QImage data to the frame
            if (!copyQImageToAVFrame(images[j], poolFrame)) {
                framePool.returnFrame(poolFrame);
                continue;
            }

            frames[j-i] = poolFrame;
        }

        // Send frames to encoder
        for (size_t j = 0; j < frames.size(); j++) {
            if (!frames[j]) {
                std::cerr << "Frame " << (i+j) << " is null, skipping" << std::endl;
                continue;
            }

            bool success = encodeFrame(frames[j]);

            // Return the frame to the pool
            framePool.returnFrame(frames[j]);

            if (!success) {
                std::cerr << "Failed to encode frame " << (i+j) << std::endl;
                return false;
            }

            uint64_t msEncoded = static_cast<uint64_t>(1000 * (i + j + 1) / fps);
            if (progressListener.ffmpegProgress(msEncoded)) {
                return false;
            }
        }
    }

    bool result = finalizeEncoding();

    auto endTime = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(endTime - startTime).count();
    std::cout << "Encoded " << images.size() << " frames in " << duration << "ms ("
              << (images.size() > 0 ? duration/images.size() : 0) << "ms per frame)" << std::endl;

    return result;
}

bool FFMpeg::encodeQImageSequence(const std::vector<QImage>& images, double fps,
                                 FfmpegProgressListener& progressListener,
                                 const std::string& title) {
    if (images.empty()) {
        std::cerr << "No images to encode" << std::endl;
        return false;
    }

    std::cout << "Starting encoding of " << images.size() << " frames";
    if (!title.empty()) {
        std::cout << " with subtitle: " << title;
    }
    std::cout << "..." << std::endl;

    auto startTime = std::chrono::high_resolution_clock::now();

    // Initialize subtitle encoder if title is provided
    AVCodecContext* subtitleCodecContext = nullptr;
    AVStream* subtitleStream = nullptr;

    if (!title.empty()) {
        // For MOV container, subtitle support is limited - try but don't fail if it doesn't work
        const AVCodec* subtitleCodec = avcodec_find_encoder_by_name("mov_text");

        if (!subtitleCodec) {
            std::cout << "Subtitle codec not available for MOV format, skipping subtitle" << std::endl;
        } else {
            subtitleStream = avformat_new_stream(m_formatContext, nullptr);
            if (subtitleStream) {
                subtitleCodecContext = avcodec_alloc_context3(subtitleCodec);
                if (subtitleCodecContext) {
                    subtitleCodecContext->codec_type = AVMEDIA_TYPE_SUBTITLE;
                    subtitleCodecContext->time_base = {1, 1000};

                    // Try to open codec, but don't fail the entire encoding if it doesn't work
                    int ret = avcodec_open2(subtitleCodecContext, subtitleCodec, nullptr);
                    if (ret < 0) {
                        char errBuf[AV_ERROR_MAX_STRING_SIZE];
                        av_strerror(ret, errBuf, AV_ERROR_MAX_STRING_SIZE);
                        std::cout << "Subtitle encoding not supported in this configuration: " << errBuf << std::endl;
                        std::cout << "Continuing without subtitle track..." << std::endl;
                        avcodec_free_context(&subtitleCodecContext);
                        subtitleCodecContext = nullptr;
                        subtitleStream = nullptr;
                    } else {
                        std::cout << "Subtitle track initialized successfully" << std::endl;
                        subtitleStream->time_base = subtitleCodecContext->time_base;
                        avcodec_parameters_from_context(subtitleStream->codecpar, subtitleCodecContext);

                        // Create and write subtitle packet
                        AVPacket* subtitlePacket = av_packet_alloc();
                        if (subtitlePacket) {
                            // Simple text format for mov_text
                            uint8_t* packetData = static_cast<uint8_t*>(av_malloc(title.length()));
                            memcpy(packetData, title.c_str(), title.length());

                            subtitlePacket->data = packetData;
                            subtitlePacket->size = static_cast<int>(title.length());
                            subtitlePacket->pts = 0;
                            subtitlePacket->dts = 0;
                            subtitlePacket->duration = 3000;
                            subtitlePacket->stream_index = subtitleStream->index;

                            av_packet_rescale_ts(subtitlePacket, subtitleCodecContext->time_base, subtitleStream->time_base);

                            ret = av_interleaved_write_frame(m_formatContext, subtitlePacket);
                            if (ret < 0) {
                                std::cout << "Failed to write subtitle, continuing without it" << std::endl;
                            }

                            av_freep(&subtitlePacket->data);
                            av_packet_free(&subtitlePacket);
                        }
                    }
                }
            }
        }
    }

    const int BATCH_SIZE = std::min(MAX_BATCH_SIZE, static_cast<int>(images.size()));
    FramePool framePool(BATCH_SIZE, m_codecContext->pix_fmt,
                       images[0].width(), images[0].height());

    for (size_t i = 0; i < images.size(); i += BATCH_SIZE) {
        size_t endIdx = std::min(i + BATCH_SIZE, images.size());
        std::vector<AVFrame*> frames(endIdx - i, nullptr);

        #pragma omp parallel for if(endIdx - i > 4)
        for (size_t j = i; j < endIdx; j++) {
            AVFrame* poolFrame = framePool.getFrame();
            if (!poolFrame) {
                std::cerr << "Failed to get frame from pool for frame " << j << std::endl;
                continue;
            }

            if (!copyQImageToAVFrame(images[j], poolFrame)) {
                framePool.returnFrame(poolFrame);
                continue;
            }

            frames[j-i] = poolFrame;
        }

        for (size_t j = 0; j < frames.size(); j++) {
            if (!frames[j]) {
                std::cerr << "Frame " << (i+j) << " is null, skipping" << std::endl;
                continue;
            }

            bool success = encodeFrame(frames[j]);
            framePool.returnFrame(frames[j]);

            if (!success) {
                std::cerr << "Failed to encode frame " << (i+j) << std::endl;
                if (subtitleCodecContext) avcodec_free_context(&subtitleCodecContext);
                return false;
            }

            uint64_t msEncoded = static_cast<uint64_t>(1000 * (i + j + 1) / fps);
            if (progressListener.ffmpegProgress(msEncoded)) {
                if (subtitleCodecContext) avcodec_free_context(&subtitleCodecContext);
                return false;
            }
        }
    }

    if (subtitleCodecContext) {
        avcodec_free_context(&subtitleCodecContext);
    }

    bool result = finalizeEncoding();

    auto endTime = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(endTime - startTime).count();
    std::cout << "Encoded " << images.size() << " frames";
    if (!title.empty()) {
        std::cout << " with subtitle";
    }
    std::cout << " in " << duration << "ms ("
              << (images.size() > 0 ? duration/images.size() : 0) << "ms per frame)" << std::endl;

    return result;
}
void FFMpeg::msToTimecode(uint64_t ms, double fps, char* timecodeBuf, size_t bufSize) {
  int64_t totalSeconds = ms / 1000;
  int hours   = static_cast<int>(totalSeconds / 3600);
  int minutes = static_cast<int>((totalSeconds % 3600) / 60);
  int seconds = static_cast<int>(totalSeconds % 60);
  int frames  = static_cast<int>((ms % 1000) * fps / 1000.0);
  std::snprintf(
          timecodeBuf, bufSize,
          "%02d:%02d:%02d:%02d",
          hours, minutes, seconds, frames
  );
}

bool FFMpeg::initializeEncoder(const std::string &filename, int width, int height, double fps, uint64_t startTimeMs) {
  // Clean up any existing resources
  if (m_formatContext) {
    avformat_free_context(m_formatContext);
    m_formatContext = nullptr;
  }
  if (m_codecContext) {
    avcodec_free_context(&m_codecContext);
    m_codecContext = nullptr;
  }

  m_videoStream = nullptr;
  m_nextPts = 0;
  m_initialized = false; // Reset initialization flag for convertQImageToAVFrame

  // Create output format context for MOV (required for ProRes with alpha)
  avformat_alloc_output_context2(&m_formatContext, nullptr, "mov", filename.c_str());
  if (!m_formatContext) {
    std::cerr << "Could not create output context" << std::endl;
    return false;
  }

  // Find ProRes encoder
  const AVCodec *codec = nullptr;
  AVPixelFormat pixFmt;

  // Try hardware-accelerated ProRes encoder first
  codec = avcodec_find_encoder_by_name("prores_videotoolbox");
  if (codec) {
    std::cout << "Using hardware-accelerated ProRes encoder (VideoToolbox)" << std::endl;
    pixFmt = AV_PIX_FMT_BGRA;
  }

  // Create stream
  m_videoStream = avformat_new_stream(m_formatContext, nullptr);
  if (!m_videoStream) {
    std::cerr << "Could not create stream" << std::endl;
    return false;
  }

  // Create codec context
  m_codecContext = avcodec_alloc_context3(codec);
  if (!m_codecContext) {
    std::cerr << "Could not create codec context" << std::endl;
    return false;
  }

  AVRational rational_fps = av_d2q(fps, 1000000);

  // Set video stream parameters
  m_videoStream->time_base = av_inv_q(rational_fps);
  m_videoStream->avg_frame_rate = rational_fps;

  // Set codec parameters
  m_codecContext->width = width;
  m_codecContext->height = height;
  m_codecContext->time_base = av_inv_q(rational_fps);
  m_codecContext->pix_fmt = pixFmt;
  m_codecContext->thread_count = 16; // Use more threads for better performance
  m_codecContext->thread_type = FF_THREAD_FRAME | FF_THREAD_SLICE; // Use both threading models

  // Explicitly set color space and range for BGRA
  m_codecContext->color_range = AVCOL_RANGE_JPEG;    // Full range (0-255)
  m_codecContext->colorspace = AVCOL_SPC_RGB;        // RGB color space
  m_codecContext->color_primaries = AVCOL_PRI_BT709; // Standard color primaries
  m_codecContext->color_trc = AVCOL_TRC_IEC61966_2_1; // sRGB transfer characteristics

  av_opt_set_int(m_codecContext->priv_data, "profile", 4, 0); // Use profile 4 (ProRes 4444)
  av_opt_set_int(m_codecContext->priv_data, "allow_hw_accel", 1, 0);
  av_opt_set_int(m_codecContext->priv_data, "realtime", 1, 0); // Prioritize speed
  m_codecContext->flags |= AV_CODEC_FLAG_LOW_DELAY; // Lower latency

  // Open codec
  int ret = avcodec_open2(m_codecContext, codec, nullptr);

  if (ret < 0) {
    return false;
  }

  // Copy parameters to stream
  avcodec_parameters_from_context(m_videoStream->codecpar, m_codecContext);

  // Open output file
  if (!(m_formatContext->oformat->flags & AVFMT_NOFILE)) {
    if (avio_open(&m_formatContext->pb, filename.c_str(), AVIO_FLAG_WRITE) < 0) {
      std::cerr << "Could not open output file" << std::endl;
      return false;
    }
  }

  startTimeMs = startTimeMs % (24 * 60*60*1000); // Wrap around to stay within 24 hours
  char timecode[12];
  FFMpeg::msToTimecode(startTimeMs, fps, timecode, sizeof(timecode));

  if (av_dict_set(&m_videoStream->metadata, "timecode", timecode, 0) < 0) {
    std::cerr << "Failed to set timecode metadata on videostream !" << std::endl;
    avcodec_free_context(&m_codecContext);
    avio_close(m_formatContext->pb);
    avformat_free_context(m_formatContext);
    return false;
  }
  if (av_dict_set(&m_formatContext->metadata, "timecode", timecode, 0) < 0) {
    std::cerr << "Failed to set timecode metadata on videostream !" << std::endl;
    avcodec_free_context(&m_codecContext);
    avio_close(m_formatContext->pb);
    avformat_free_context(m_formatContext);
    return false;
  }


  // Write header
  if (avformat_write_header(m_formatContext, nullptr) < 0) {
    std::cerr << "Could not write header" << std::endl;
    return false;
  }

  std::cout << "Dumping format context after writing header:" << std::endl;
  av_dump_format(m_formatContext, 0, "output_path", 1);

  std::cout << "FFMpeg::initializeEncoder: Encoder initialized successfully  for file " << filename << std::endl;
  return true;
}

