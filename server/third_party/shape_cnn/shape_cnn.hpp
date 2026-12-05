// shape_cnn.hpp: recognise one hand-drawn shape, with no dependencies beyond C++17.
//
//     shape_cnn::Model model = shape_cnn::Model::load("shape_cnn.bin");
//     shape_cnn::Prediction p = model.predict(ink, width, height, stride);
//     // p.label is "arrow", p.probability 0.97, ...
//
// `ink` is an 8-bit grey image with the ink white (above 64) on black, such as the ink masks
// Inkcast collects. `frame()` turns it into the model's 64x64 input exactly as the Python code
// does (common.to_frame, including Pillow's 8-bit box resize), so both give the same answers.
// The weights file comes from export_cpp.py; its layout is described there.
//
// Build with optimisation that vectorises loops: -O3 (CMake's Release default) or MSVC /O2.
// Then one drawing takes a few tens of milliseconds on a laptop core; at GCC -O2 several times that.
//
// MIT licence, see LICENSE.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#if defined(_MSC_VER) || defined(__GNUC__) || defined(__clang__)
#define SHAPE_CNN_RESTRICT __restrict
#else
#define SHAPE_CNN_RESTRICT
#endif

namespace shape_cnn {

struct Prediction {
    int index = -1;                   // into Model::classes()
    std::string label;                // such as "rectangle"
    float probability = 0;            // of `label`, 0..1
    std::vector<float> probabilities; // one per class
};

class Model {
public:
    static Model load(const std::string& path) {
        std::ifstream f(path, std::ios::binary);
        if (!f) throw std::runtime_error("shape_cnn: cannot open " + path);
        std::vector<char> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        return from_bytes(data.data(), data.size());
    }

    static Model from_bytes(const void* bytes, size_t size) {
        Reader r{static_cast<const unsigned char*>(bytes), size, 0};
        Model m;
        if (r.take(8) != std::string("SHAPECNN")) throw std::runtime_error("shape_cnn: not a weights file");
        if (r.u32() != 1) throw std::runtime_error("shape_cnn: unsupported weights version");
        m.size_ = static_cast<int>(r.u32());
        m.box_ = static_cast<int>(r.u32());
        uint32_t n = r.u32();
        for (uint32_t i = 0; i < n; i++) m.classes_.push_back(r.take(r.u32()));
        uint32_t nconv = r.u32();
        for (uint32_t i = 0; i < nconv; i++) {
            Layer l = r.layer(9);
            // Stored out x in x 3 x 3; keep it as 3 x 3 x in x out for the channels-last loop.
            std::vector<float> t(l.weight.size());
            for (uint32_t o = 0; o < l.out; o++)
                for (uint32_t c = 0; c < l.in; c++)
                    for (int k = 0; k < 9; k++) t[(k * l.in + c) * l.out + o] = l.weight[(o * l.in + c) * 9 + k];
            l.weight = std::move(t);
            m.convs_.push_back(std::move(l));
        }
        m.pool_ = static_cast<int>(r.u32());
        uint32_t nlin = r.u32();
        for (uint32_t i = 0; i < nlin; i++) m.linears_.push_back(r.layer(1));
        if (r.pos != r.size) throw std::runtime_error("shape_cnn: trailing bytes in weights file");
        if (m.size_ <= 0 || m.box_ <= 0 || m.box_ > m.size_ || m.convs_.size() % 2 || m.linears_.size() != 2 ||
            m.linears_.back().out != m.classes_.size())
            throw std::runtime_error("shape_cnn: weights file doesn't describe this network");
        return m;
    }

    const std::vector<std::string>& classes() const { return classes_; }
    int input_size() const { return size_; }

    // The model's input for an ink image: size x size floats in 0..1, row by row.
    // Empty (all zero) if there is no ink.
    std::vector<float> frame(const uint8_t* ink, int width, int height, int stride) const {
        int x0 = width, y0 = height, x1 = -1, y1 = -1;
        for (int y = 0; y < height; y++)
            for (int x = 0; x < width; x++)
                if (ink[y * stride + x] > 64) {
                    x0 = std::min(x0, x); x1 = std::max(x1, x);
                    y0 = std::min(y0, y); y1 = std::max(y1, y);
                }
        std::vector<float> out(size_ * size_, 0.0f);
        if (x1 < 0) return out;
        int w = x1 - x0 + 1, h = y1 - y0 + 1;
        std::vector<uint8_t> crop(w * h);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
                crop[y * w + x] = ink[(y0 + y) * stride + x0 + x] > 64 ? 255 : 0;

        // Thicken thin strokes by about 1.5 output pixels so they survive the shrink.
        double s = static_cast<double>(box_) / std::max(h, w);
        int r = std::min(7, static_cast<int>(std::nearbyint(0.75 / s)));  // round half to even, like Python
        if (r > 0) crop = grow(crop, w, h, r);

        int nw = std::max(1, static_cast<int>(std::nearbyint(w * s)));
        int nh = std::max(1, static_cast<int>(std::nearbyint(h * s)));
        std::vector<uint8_t> small = resize_box(crop, w, h, nw, nh);
        int oy = (size_ - nh) / 2, ox = (size_ - nw) / 2;
        float mx = 1.0f;
        for (uint8_t v : small) mx = std::max(mx, static_cast<float>(v));
        for (int y = 0; y < nh; y++)
            for (int x = 0; x < nw; x++)
                out[(oy + y) * size_ + ox + x] = static_cast<float>(small[y * nw + x]) / mx;
        return out;
    }

    // Raw class scores for a framed input (size x size floats).
    std::vector<float> logits(const std::vector<float>& input) const {
        if (static_cast<int>(input.size()) != size_ * size_) throw std::invalid_argument("shape_cnn: wrong input size");
        std::vector<float> x = input, y;
        int c = 1, h = size_, w = size_;
        for (size_t i = 0; i < convs_.size(); i++) {
            conv3x3_relu(convs_[i], x, c, h, w, y);
            x.swap(y);
            c = static_cast<int>(convs_[i].out);
            if (i % 2 == 1) {
                maxpool2(x, c, h, w, y);
                x.swap(y);
                h /= 2; w /= 2;
            }
        }
        // Activations are channels-last (h x w x c). Adaptive average pool to pool_ x pool_,
        // flattened channel by channel as PyTorch does.
        std::vector<float> v(c * pool_ * pool_);
        for (int ch = 0; ch < c; ch++)
            for (int py = 0; py < pool_; py++)
                for (int px = 0; px < pool_; px++) {
                    int ya = py * h / pool_, yb = ((py + 1) * h + pool_ - 1) / pool_;
                    int xa = px * w / pool_, xb = ((px + 1) * w + pool_ - 1) / pool_;
                    float sum = 0;
                    for (int yy = ya; yy < yb; yy++)
                        for (int xx = xa; xx < xb; xx++) sum += x[(static_cast<size_t>(yy) * w + xx) * c + ch];
                    v[(ch * pool_ + py) * pool_ + px] = sum / static_cast<float>((yb - ya) * (xb - xa));
                }
        std::vector<float> hidden = linear(linears_[0], v);
        for (float& a : hidden) a = std::max(a, 0.0f);
        return linear(linears_[1], hidden);
    }

    Prediction predict(const uint8_t* ink, int width, int height, int stride) const {
        std::vector<float> z = logits(frame(ink, width, height, stride));
        Prediction p;
        float mx = *std::max_element(z.begin(), z.end()), sum = 0;
        for (float& a : z) sum += (a = std::exp(a - mx));
        for (float& a : z) a /= sum;
        p.index = static_cast<int>(std::max_element(z.begin(), z.end()) - z.begin());
        p.label = classes_[p.index];
        p.probability = z[p.index];
        p.probabilities = std::move(z);
        return p;
    }

private:
    struct Layer {
        uint32_t out = 0, in = 0;
        std::vector<float> weight, bias;  // weight: out x in x k
    };

    struct Reader {
        const unsigned char* p;
        size_t size, pos;
        void need(size_t n) const {
            if (size - pos < n) throw std::runtime_error("shape_cnn: weights file is cut short");
        }
        uint32_t u32() {
            need(4);
            uint32_t v = p[pos] | p[pos + 1] << 8 | p[pos + 2] << 16 | static_cast<uint32_t>(p[pos + 3]) << 24;
            pos += 4;
            return v;
        }
        std::string take(size_t n) {
            need(n);
            std::string s(reinterpret_cast<const char*>(p + pos), n);
            pos += n;
            return s;
        }
        std::vector<float> floats(size_t n) {
            if (n > (size - pos) / 4) throw std::runtime_error("shape_cnn: weights file is cut short");
            std::vector<float> v(n);
            for (size_t i = 0; i < n; i++) {
                uint32_t bits = u32();
                std::memcpy(&v[i], &bits, 4);
            }
            return v;
        }
        Layer layer(size_t k) {
            Layer l;
            l.out = u32();
            l.in = u32();
            l.weight = floats(static_cast<size_t>(l.out) * l.in * k);
            l.bias = floats(l.out);
            return l;
        }
    };

    // Dilate by a (2r+1) x (2r+1) square, as common.grow does.
    static std::vector<uint8_t> grow(const std::vector<uint8_t>& in, int w, int h, int r) {
        std::vector<uint8_t> rows(in.size()), out(in.size());
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                uint8_t m = 0;
                for (int yy = std::max(0, y - r); yy <= std::min(h - 1, y + r); yy++) m = std::max(m, in[yy * w + x]);
                rows[y * w + x] = m;
            }
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                uint8_t m = 0;
                for (int xx = std::max(0, x - r); xx <= std::min(w - 1, x + r); xx++) m = std::max(m, rows[y * w + xx]);
                out[y * w + x] = m;
            }
        return out;
    }

    // Pillow's Image.resize(..., Image.BOX) for 8-bit images (libImaging/Resample.c in Pillow 13):
    // fixed-point coefficients and two passes, each rounded to 8 bits. Reproduced exactly
    // so the C++ frame matches the one the model was trained on, pixel for pixel.
    static constexpr int kPrecisionBits = 32 - 8 - 2;

    static void box_coeffs(int in_size, int out_size, std::vector<int>& bounds, std::vector<int32_t>& kk, int& ksize) {
        double scale = static_cast<double>(in_size) / out_size;
        double filterscale = scale < 1.0 ? 1.0 : scale;
        double support = 0.5 * filterscale;
        ksize = static_cast<int>(std::ceil(support)) * 2 + 1;
        bounds.assign(out_size * 2, 0);
        kk.assign(static_cast<size_t>(out_size) * ksize, 0);
        std::vector<double> k(ksize);
        for (int xx = 0; xx < out_size; xx++) {
            double center = (xx + 0.5) * scale;
            double ww = 0.0, ss = 1.0 / filterscale;
            int xmin = static_cast<int>(center - support + 0.5);
            if (xmin < 0) xmin = 0;
            int xmax = static_cast<int>(center + support + 0.5);
            if (xmax > in_size) xmax = in_size;
            xmax -= xmin;
            for (int x = 0; x < xmax; x++) {
                double t = (x + xmin - center + 0.5) * ss;
                k[x] = (t > -0.5 && t <= 0.5) ? 1.0 : 0.0;
                ww += k[x];
            }
            for (int x = 0; x < xmax; x++) {
                double v = ww != 0.0 ? k[x] / ww : k[x];
                kk[xx * ksize + x] = v < 0 ? static_cast<int32_t>(-0.5 + v * (1 << kPrecisionBits))
                                           : static_cast<int32_t>(0.5 + v * (1 << kPrecisionBits));
            }
            bounds[xx * 2] = xmin;
            bounds[xx * 2 + 1] = xmax;
        }
    }

    static uint8_t clip8(int32_t v) {
        if (v >= (1 << kPrecisionBits << 8)) return 255;
        if (v <= 0) return 0;
        return static_cast<uint8_t>(v >> kPrecisionBits);
    }

    // One pass over rows [first, first + rows) of src (src_w wide): each output column is a
    // weighted sum of the input pixels its bounds name.
    static std::vector<uint8_t> hpass(const std::vector<uint8_t>& src, int src_w, int first, int rows, int nw,
                                      const std::vector<int>& b, const std::vector<int32_t>& kk, int ks) {
        std::vector<uint8_t> out(static_cast<size_t>(rows) * nw);
        for (int y = 0; y < rows; y++)
            for (int xx = 0; xx < nw; xx++) {
                int32_t acc = 1 << (kPrecisionBits - 1);
                const int32_t* k = &kk[xx * ks];
                const uint8_t* row = &src[static_cast<size_t>(first + y) * src_w + b[xx * 2]];
                for (int x = 0; x < b[xx * 2 + 1]; x++) acc += row[x] * k[x];
                out[static_cast<size_t>(y) * nw + xx] = clip8(acc);
            }
        return out;
    }

    // The vertical pass: output row yy sums source rows from b[yy * 2] - row0.
    static std::vector<uint8_t> vpass(const std::vector<uint8_t>& src, int w, int row0, int nh,
                                      const std::vector<int>& b, const std::vector<int32_t>& kk, int ks) {
        std::vector<uint8_t> out(static_cast<size_t>(w) * nh);
        for (int yy = 0; yy < nh; yy++) {
            const int32_t* k = &kk[yy * ks];
            int ymin = b[yy * 2] - row0, ymax = b[yy * 2 + 1];
            for (int xx = 0; xx < w; xx++) {
                int32_t acc = 1 << (kPrecisionBits - 1);
                for (int y = 0; y < ymax; y++) acc += src[static_cast<size_t>(ymin + y) * w + xx] * k[y];
                out[static_cast<size_t>(yy) * w + xx] = clip8(acc);
            }
        }
        return out;
    }

    static std::vector<uint8_t> resize_box(const std::vector<uint8_t>& in, int w, int h, int nw, int nh) {
        bool need_h = nw != w, need_v = nh != h;
        if (!need_h && !need_v) return in;
        std::vector<int> bh, bv;
        std::vector<int32_t> kh, kv;
        int ksh = 0, ksv = 0;
        box_coeffs(w, nw, bh, kh, ksh);
        box_coeffs(h, nh, bv, kv, ksv);
        // Pillow runs the vertical pass first when the height shrinks more than twice as much
        // as the width; the order changes the rounding, so follow it.
        bool horizontal_first = !((h - nh) > 0 && (h - nh) > (w - nw) * 2);
        if (horizontal_first) {
            int first = 0;
            std::vector<uint8_t> tmp = in;
            if (need_h) {  // only over the rows the vertical pass will read
                first = bv[0];
                int last = bv[(nh - 1) * 2] + bv[(nh - 1) * 2 + 1];
                tmp = hpass(in, w, first, last - first, nw, bh, kh, ksh);
            }
            return need_v ? vpass(tmp, nw, first, nh, bv, kv, ksv) : tmp;
        }
        std::vector<uint8_t> tmp = vpass(in, w, 0, nh, bv, kv, ksv);
        return need_h ? hpass(tmp, w, 0, nh, nw, bh, kh, ksh) : tmp;
    }

    // 3x3 convolution, padding 1, with bias, then ReLU, channels-last: x is h x w x c, and the
    // weights are 3 x 3 x c x out. The inner loop runs over the output channels.
    static void conv3x3_relu(const Layer& l, const std::vector<float>& x, int c, int h, int w, std::vector<float>& y) {
        const int n = static_cast<int>(l.out);
        y.resize(static_cast<size_t>(h) * w * n);
        for (int yy = 0; yy < h; yy++)
            for (int xx = 0; xx < w; xx++) {
                float* SHAPE_CNN_RESTRICT acc = &y[(static_cast<size_t>(yy) * w + xx) * n];
                std::copy(l.bias.begin(), l.bias.end(), acc);
                for (int ky = 0; ky < 3; ky++) {
                    int sy = yy + ky - 1;
                    if (sy < 0 || sy >= h) continue;
                    for (int kx = 0; kx < 3; kx++) {
                        int sx = xx + kx - 1;
                        if (sx < 0 || sx >= w) continue;
                        const float* in = &x[(static_cast<size_t>(sy) * w + sx) * c];
                        const float* wt = &l.weight[static_cast<size_t>(ky * 3 + kx) * c * n];
                        for (int i = 0; i < c; i++) {
                            float v = in[i];
                            if (v == 0.0f) continue;  // most inputs are 0: background, or cut by ReLU
                            const float* SHAPE_CNN_RESTRICT wr = wt + static_cast<size_t>(i) * n;
                            for (int o = 0; o < n; o++) acc[o] += v * wr[o];
                        }
                    }
                }
                for (int o = 0; o < n; o++) acc[o] = std::max(acc[o], 0.0f);
            }
    }

    static void maxpool2(const std::vector<float>& x, int c, int h, int w, std::vector<float>& y) {
        int oh = h / 2, ow = w / 2;
        y.resize(static_cast<size_t>(oh) * ow * c);
        for (int yy = 0; yy < oh; yy++)
            for (int xx = 0; xx < ow; xx++)
                for (int ch = 0; ch < c; ch++) {
                    auto at = [&](int dy, int dx) { return x[((static_cast<size_t>(yy) * 2 + dy) * w + xx * 2 + dx) * c + ch]; };
                    y[(static_cast<size_t>(yy) * ow + xx) * c + ch] = std::max(std::max(at(0, 0), at(0, 1)), std::max(at(1, 0), at(1, 1)));
                }
    }

    static std::vector<float> linear(const Layer& l, const std::vector<float>& x) {
        if (x.size() != l.in) throw std::runtime_error("shape_cnn: layer sizes don't match");
        std::vector<float> y(l.out);
        for (uint32_t o = 0; o < l.out; o++) {
            float s = l.bias[o];
            for (uint32_t i = 0; i < l.in; i++) s += l.weight[static_cast<size_t>(o) * l.in + i] * x[i];
            y[o] = s;
        }
        return y;
    }

    int size_ = 0, box_ = 0, pool_ = 0;
    std::vector<std::string> classes_;
    std::vector<Layer> convs_, linears_;
};

}  // namespace shape_cnn
