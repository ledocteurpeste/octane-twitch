/* Copy the audio and video packets from one initialized fMP4 segment into MPEG-TS. */
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/dict.h>
#include <libavutil/mem.h>
#include <stdio.h>
#include <string.h>

struct input_buffer {
    const uint8_t *data;
    int size;
    int offset;
};

static int read_input(void *opaque, uint8_t *dest, int wanted) {
    struct input_buffer *input = opaque;
    int count = FFMIN(wanted, input->size - input->offset);
    if (count <= 0) return AVERROR_EOF;
    memcpy(dest, input->data + input->offset, count);
    input->offset += count;
    return count;
}

static int64_t seek_input(void *opaque, int64_t offset, int whence) {
    struct input_buffer *input = opaque;
    switch (whence & ~AVSEEK_FORCE) {
        case AVSEEK_SIZE: return input->size;
        case SEEK_SET: break;
        case SEEK_CUR: offset += input->offset; break;
        case SEEK_END: offset += input->size; break;
        default: return AVERROR(EINVAL);
    }
    if (offset < 0 || offset > input->size) return AVERROR(EINVAL);
    return input->offset = offset;
}

int octane_remux(const uint8_t *data, int size, uint8_t **result_data) {
    struct input_buffer buffer = { data, size, 0 };
    uint8_t *io_buf = av_malloc(32768);
    if (!io_buf) return AVERROR(ENOMEM);
    AVIOContext *io = avio_alloc_context(io_buf, 32768, 0, &buffer, read_input, NULL, seek_input);
    if (!io) {
        av_free(io_buf);
        return AVERROR(ENOMEM);
    }
    AVFormatContext *input = avformat_alloc_context();
    AVFormatContext *output = NULL;
    AVPacket *packet = NULL;
    AVDictionary *options = NULL;
    int *streams = NULL;
    int result = AVERROR(ENOMEM);
    if (!input) goto done;
    input->pb = io;
    input->flags |= AVFMT_FLAG_CUSTOM_IO;
    result = avformat_open_input(&input, NULL, av_find_input_format("mov"), NULL);
    if (result < 0) goto done;
    result = avformat_alloc_output_context2(&output, NULL, "mpegts", NULL);
    if (result < 0) goto done;

    streams = av_malloc_array(input->nb_streams, sizeof(*streams));
    packet = av_packet_alloc();
    if (!streams || !packet) {
        result = AVERROR(ENOMEM);
        goto done;
    }
    for (unsigned i = 0; i < input->nb_streams; i++) {
        AVStream *source = input->streams[i];
        AVCodecParameters *params = source->codecpar;
        streams[i] = -1;
        if (params->codec_id != AV_CODEC_ID_H264 && params->codec_id != AV_CODEC_ID_AAC)
            continue;
        AVStream *dest = avformat_new_stream(output, NULL);
        if (!dest) {
            result = AVERROR(ENOMEM);
            goto done;
        }
        result = avcodec_parameters_copy(dest->codecpar, params);
        if (result < 0) goto done;
        dest->codecpar->codec_tag = 0;
        dest->time_base = source->time_base;
        streams[i] = dest->index;
    }
    if (output->nb_streams == 0) {
        result = AVERROR_STREAM_NOT_FOUND;
        goto done;
    }

    result = avio_open_dyn_buf(&output->pb);
    if (result < 0) goto done;
    output->avoid_negative_ts = AVFMT_AVOID_NEG_TS_DISABLED;
    result = av_dict_set(&options, "mpegts_copyts", "1", 0);
    if (result < 0) goto done;
    result = avformat_write_header(output, &options);
    if (result < 0) goto done;

    while ((result = av_read_frame(input, packet)) >= 0) {
        int index = streams[packet->stream_index];
        if (index < 0) {
            av_packet_unref(packet);
            continue;
        }
        AVStream *source = input->streams[packet->stream_index];
        AVStream *dest = output->streams[index];
        av_packet_rescale_ts(packet, source->time_base, dest->time_base);
        packet->stream_index = index;
        packet->pos = -1;
        result = av_interleaved_write_frame(output, packet);
        if (result < 0) goto done;
    }
    if (result == AVERROR_EOF) result = av_write_trailer(output);

done:
    av_dict_free(&options);
    av_packet_free(&packet);
    av_free(streams);
    avformat_close_input(&input);
    av_freep(&io->buffer);
    avio_context_free(&io);
    if (output) {
        if (output->pb) {
            uint8_t *bytes = NULL;
            int count = avio_close_dyn_buf(output->pb, &bytes);
            if (result >= 0 && count > 0) {
                *result_data = bytes;
                result = count;
            } else {
                av_free(bytes);
                if (result >= 0) result = AVERROR_INVALIDDATA;
            }
        }
        avformat_free_context(output);
    }
    return result;
}
