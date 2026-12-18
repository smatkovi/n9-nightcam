/* FCamN9.h - declarations for the FCam 1.2.2 library that ships on the Nokia N9
 * (/usr/lib/libFCam.so.1, MeeGo 1.2 Harmattan PR1.2+).
 *
 * The N9's FCam development headers (libfcam-dev) are no longer downloadable.
 * This header is derived from the BSD-licensed Stanford FCam headers (notice
 * below) and was adjusted to the N9 library's binary interface: virtual
 * function order was read from the library's vtables, field offsets from its
 * constructors.  Only what the Nachtkamera uses is declared; classes whose
 * private layout is not needed are given opaque storage of at least the real
 * size.  The library itself is not part of this project - link against the copy
 * on the phone.
 *
 * Copyright (c) 2010, Stanford University
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *     * Redistributions of source code must retain the above copyright
 *       notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above copyright
 *       notice, this list of conditions and the following disclaimer in the
 *       documentation and/or other materials provided with the distribution.
 *     * Neither the name of Stanford University nor the
 *       names of its contributors may be used to endorse or promote products
 *       derived from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY STANFORD UNIVERSITY ''AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL STANFORD UNIVERSITY BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */
#ifndef FCAM_N9_COMPAT_H
#define FCAM_N9_COMPAT_H

#include <pthread.h>
#include <sys/time.h>
#include <time.h>
#include <set>
#include <string>
#include <vector>
#include <tr1/memory>

namespace FCam {

// ---------------------------------------------------------------- Base.h
enum ImageFormat { RGB24 = 0, RGB16, UYVY, YUV24, RAW, UNKNOWN };
enum BayerPattern { RGGB = 0, BGGR, GRBG, GBRG, NotBayer };
int bytesPerPixel(ImageFormat);

struct Size {
    Size() : width(0), height(0) {}
    Size(int w, int h) : width(w), height(h) {}
    int width, height;
};

struct Rect {
    Rect() : x(0), y(0), width(0), height(0) {}
    Rect(int x_, int y_, int w_, int h_) : x(x_), y(y_), width(w_), height(h_) {}
    int x, y, width, height;
};

// ---------------------------------------------------------------- Time.h
class Time {
public:
    static Time now();
    static Time monotonic();
    Time() { t.tv_sec = 0; t.tv_usec = 0; }
    Time(int s, int us) { t.tv_sec = s; t.tv_usec = us; }
    int s() const { return t.tv_sec; }
    int us() const { return t.tv_usec; }
    Time operator+(int usecs) const;
    Time operator+=(int usecs);
    int operator-(const Time &other) const;   // microseconds
    bool operator<(const Time &other) const;
    bool operator>(const Time &other) const;
    bool operator>=(const Time &other) const;
    bool operator<=(const Time &other) const;
    bool operator==(const Time &other) const;
    bool operator!=(const Time &other) const;
private:
    timeval t;
};

// ---------------------------------------------------------------- Image.h
// 44 bytes, offsets from Image::Image(int, int, ImageFormat).
class Image {
public:
    Size size() const { return _size; }
    unsigned int width() const { return _size.width; }
    unsigned int height() const { return _size.height; }
    ImageFormat type() const { return _type; }
    unsigned int bytesPerPixel() const { return _bytesPerPixel; }
    unsigned int bytesPerRow() const { return _bytesPerRow; }
    bool valid() const { return data != Image::Discard && data != Image::AutoAllocate; }
    unsigned char *operator()(unsigned int x, unsigned int y) const {
        return data + _bytesPerPixel * x + _bytesPerRow * y;
    }

    static unsigned char *Discard;
    static unsigned char *AutoAllocate;

    Image();
    Image(Size, ImageFormat);
    Image(int, int, ImageFormat);
    Image(Size, ImageFormat, unsigned char *, int srcBytesPerRow = -1);
    Image(int, int, ImageFormat, unsigned char *, int srcBytesPerRow = -1);
    Image(const Image &other);
    ~Image();
    const Image &operator=(const Image &other);
    Image copy() const;
    Image subImage(unsigned int x, unsigned int y, Size) const;
    void copyFrom(const Image &);
    bool lock(int timeout = -1);
    void unlock();
    bool operator==(const Image &) const;
    void debug(const char *name = "") const;

private:
    Size _size;                     //  0
    ImageFormat _type;              //  8
    unsigned int _bytesPerPixel;    // 12
    unsigned int _bytesPerRow;      // 16
    unsigned char *data;            // 20
    unsigned char *buffer;          // 24
    unsigned int bytesAllocated;    // 28
    unsigned int *refCount;         // 32
    pthread_mutex_t *mutex;         // 36
    bool memMapped;                 // 40
    bool holdingLock;               // 41
    void setBuffer(unsigned char *b, unsigned char *d = 0);
};

// ---------------------------------------------------------------- Histogram.h / SharpnessMap.h
class HistogramConfig {
public:
    HistogramConfig() : buckets(64), enabled(false) {}
    Rect region;
    unsigned buckets;
    bool enabled;
};

class Histogram {
    unsigned _buckets, _channels;
    Rect _region;
    std::vector<unsigned> _data;
public:
    Histogram() : _buckets(0), _channels(0) {}
    unsigned operator()(int b, int c) const { return _data[b * _channels + c]; }
    unsigned operator()(int b) const {
        unsigned r = 0;
        for (unsigned c = 0; c < _channels; c++) r += (*this)(b, c);
        return r;
    }
    bool valid() const { return _data.size() != 0; }
    unsigned buckets() const { return _buckets; }
    unsigned channels() const { return _channels; }
    Rect region() const { return _region; }
};

class SharpnessMapConfig {
public:
    SharpnessMapConfig() : enabled(false) {}
    Size size;
    bool enabled;
};

class SharpnessMap {
    Size _size;
    unsigned _channels;
    std::vector<unsigned> _data;
public:
    SharpnessMap() : _channels(0) {}
    unsigned operator()(int x, int y, int c) const {
        return _data[(y * _size.width + x) * _channels + c];
    }
    unsigned operator()(int x, int y) const {
        unsigned t = 0;
        for (unsigned c = 0; c < _channels; c++) t += (*this)(x, y, c);
        return t;
    }
    bool valid() const { return _data.size() != 0; }
    unsigned channels() const { return _channels; }
    const Size &size() const { return _size; }
    int width() const { return _size.width; }
    int height() const { return _size.height; }
};

// ---------------------------------------------------------------- Event.h
class EventGenerator {
};

class Event {
public:
    EventGenerator *creator;
    int type;
    int data;
    Time time;
    std::string description;
    enum { Error = 0, Warning, FocusPressed, FocusReleased, ShutterPressed, ShutterReleased };
};

bool getNextEvent(Event *);
bool getNextEvent(Event *, int type);

// ---------------------------------------------------------------- Shot.h
class Action;

// 140 bytes, offsets from Shot::Shot().
class Shot {
public:
    Image image;                    //   0
    int exposure;                   //  44  microseconds
    int frameTime;                  //  48  microseconds
    float gain;                     //  52
    int whiteBalance;               //  56  Kelvin
    HistogramConfig histogram;      //  60
    SharpnessMapConfig sharpness;   //  84
    bool wanted;                    //  96
    int id;                         // 100

    void addAction(const Action &);
    void clearActions();
    const std::set<Action *> &actions() const { return _actions; }

    Shot();
    ~Shot();
    Shot(const Shot &other);
    const Shot &operator=(const Shot &other);

    void setColorMatrix(const int *);
    const std::vector<int> &colorMatrix() const { return _colorMatrix; }
    void clearColorMatrix();

private:
    static int _id;
    static pthread_mutex_t _idLock;
    std::set<Action *> _actions;    // 104
    std::vector<int> _colorMatrix;  // 128
};

// ---------------------------------------------------------------- Platform.h
// No virtual destructor in the N9 library (vtable has six slots).
class Platform {
public:
    virtual BayerPattern bayerPattern() const = 0;
    virtual void rawToRGBColorMatrix(int kelvin, int *matrix, int *wbc) const = 0;
    virtual const std::string &manufacturer() const = 0;
    virtual const std::string &model() const = 0;
    virtual unsigned short minRawValue() const = 0;
    virtual unsigned short maxRawValue() const = 0;
};

// ---------------------------------------------------------------- Frame.h
// Offsets from _Frame::_Frame(); vptr at 0.
struct _Frame : public EventGenerator {
    _Frame();
    virtual ~_Frame();
    Image image;                    //   4
    Time exposureStartTime;         //  48
    Time exposureEndTime;           //  56
    Time processingDoneTime;        //  64
    int exposure;                   //  72
    int frameTime;                  //  76
    float gain;                     //  80
    int whiteBalance;               //  84
    Histogram histogram;            //  88
    SharpnessMap sharpness;         // 124
    char tags_[24];                 // 148  std::tr1::unordered_map<std::string, TagValue>

    const Shot &shot() const { return baseShot(); }
    virtual const Shot &baseShot() const = 0;
    virtual const Platform &platform() const = 0;
    virtual void debug(const char *name = "") const;
};

class Frame {
protected:
    std::tr1::shared_ptr<_Frame> ptr;
public:
    virtual ~Frame();
    bool valid() const { return (bool)ptr; }
    bool operator==(const Frame &other) const { return ptr == other.ptr; }
    Image image() const { return ptr->image; }
    Time exposureStartTime() const { return ptr->exposureStartTime; }
    Time exposureEndTime() const { return ptr->exposureEndTime; }
    Time processingDoneTime() const { return ptr->processingDoneTime; }
    int exposure() const { return ptr->exposure; }
    int frameTime() const { return ptr->frameTime; }
    float gain() const { return ptr->gain; }
    int whiteBalance() const { return ptr->whiteBalance; }
    const Histogram &histogram() const { return ptr->histogram; }
    const SharpnessMap &sharpness() const { return ptr->sharpness; }
    const Shot &shot() const { return ptr->shot(); }
    virtual const Platform &platform() const;
    void debug(const char *name = "") const { ptr->debug(name); }
};

// ---------------------------------------------------------------- Device.h
class Device : public EventGenerator {
public:
    virtual void tagFrame(Frame) = 0;
    virtual ~Device() {}
};

// ---------------------------------------------------------------- Sensor.h
// Virtual order from the N9 library's vtable for FCam::Sensor / FCam::N9::Sensor.
class Sensor : public Device {
public:
    enum DropPolicy { DropNewest = 0, DropOldest };

    Sensor();
    virtual ~Sensor();
    virtual void capture(const Shot &) = 0;
    virtual void capture(const std::vector<Shot> &) = 0;
    virtual void stream(const Shot &) = 0;
    virtual void stream(const std::vector<Shot> &) = 0;
    virtual bool streaming() = 0;
    virtual void stopStreaming() = 0;
    virtual void start() = 0;
    virtual int initialize(int timeout) = 0;   // power up, start threads; 0 ok, -1 error
    virtual void stop() = 0;
    virtual int framesPending() const = 0;
    virtual int shotsPending() const = 0;
    virtual int maxExposure() const = 0;
    virtual int minExposure() const = 0;
    virtual int maxFrameTime() const = 0;
    virtual int minFrameTime() const = 0;
    virtual float maxGain() const = 0;
    virtual float minGain() const;
    virtual Size minImageSize() const = 0;
    virtual Size maxImageSize() const;
    virtual int maxHistogramRegions() const;
    virtual int rollingShutterTime(const Shot &) const = 0;
    virtual const Platform &platform() const = 0;
    virtual Frame getBaseFrame() = 0;
    virtual void enforceDropPolicy() = 0;
    virtual void tagFrame(Frame);

    Frame getFrame() { return getBaseFrame(); }
    void attach(Device *);
    void setFrameLimit(int);
    int getFrameLimit();
    void setDropPolicy(DropPolicy);
    DropPolicy getDropPolicy();

private:
    char _base_[24];                // devices, dropPolicy, frameLimit -> 28 bytes
};

// ---------------------------------------------------------------- Lens.h
class Lens : public Device {
public:
    virtual ~Lens();
    virtual void setFocus(float diopters, float speed = -1) = 0;
    virtual float getFocus() const = 0;
    virtual float farFocus() const = 0;
    virtual float nearFocus() const = 0;
    virtual bool focusChanging() const = 0;
    virtual int focusLatency() const = 0;
    virtual float minFocusSpeed() const = 0;
    virtual float maxFocusSpeed() const = 0;
    virtual void setZoom(float, float speed = -1) = 0;
    virtual float getZoom() const = 0;
    virtual float minZoom() const = 0;
    virtual float maxZoom() const = 0;
    virtual bool zoomChanging() const = 0;
    virtual int zoomLatency() const = 0;
    virtual float minZoomSpeed() const = 0;
    virtual float maxZoomSpeed() const = 0;
    virtual void setAperture(float, float speed = -1) = 0;
    virtual float getAperture() const = 0;
    virtual float wideAperture(float zoom) const = 0;
    virtual float narrowAperture(float zoom) const = 0;
    virtual bool apertureChanging() const = 0;
    virtual int apertureLatency() const = 0;
    virtual float minApertureSpeed() const = 0;
    virtual float maxApertureSpeed() const = 0;
};

// ---------------------------------------------------------------- processing
void autoExpose(Shot *s, const Frame &f, float maxGain = 32.0f,
                int maxExposure = 125000, float smoothness = 0.5f);
void autoWhiteBalance(Shot *s, const Frame &f, int minWB = 3200,
                      int maxWB = 7000, float smoothness = 0.5f);
Image demosaic(Frame src, float contrast = 50.0f, bool denoise = true,
               int blackLevel = 25, float gamma = 2.2f);
void saveJPEG(Frame, std::string filename, int quality = 80);
void saveJPEG(Image, std::string filename, int quality = 80);
void saveDNG(Frame frame, const std::string &filename);

// ---------------------------------------------------------------- N9 platform
namespace N9 {

class Sensor : public FCam::Sensor {
public:
    Sensor();
    ~Sensor();
    void capture(const Shot &);
    void capture(const std::vector<Shot> &);
    void stream(const Shot &);
    void stream(const std::vector<Shot> &);
    bool streaming();
    void stopStreaming();
    void start();
    int initialize(int timeout);
    void stop();
    int framesPending() const;
    int shotsPending() const;
    int maxExposure() const;
    int minExposure() const;
    int maxFrameTime() const;
    int minFrameTime() const;
    float maxGain() const;
    float minGain() const;
    Size minImageSize() const;
    Size maxImageSize() const;
    int rollingShutterTime(const Shot &) const;
    const Platform &platform() const;
    Frame getBaseFrame();
    void enforceDropPolicy();

private:
    char _n9_[44];                  // streamingShot, daemon, requestMutex, shotsPending_ -> 72 bytes
};

class Lens : public FCam::Lens {
public:
    Lens();
    ~Lens();
    void tagFrame(Frame);
    void setFocus(float diopters, float speed = -1);
    float getFocus() const;
    float farFocus() const;
    float nearFocus() const;
    bool focusChanging() const;
    int focusLatency() const;
    float minFocusSpeed() const;
    float maxFocusSpeed() const;
    void setZoom(float, float speed = -1);
    float getZoom() const;
    float minZoom() const;
    float maxZoom() const;
    bool zoomChanging() const;
    int zoomLatency() const;
    float minZoomSpeed() const;
    float maxZoomSpeed() const;
    void setAperture(float, float speed = -1);
    float getAperture() const;
    float wideAperture(float zoom) const;
    float narrowAperture(float zoom) const;
    bool apertureChanging() const;
    int apertureLatency() const;
    float minApertureSpeed() const;
    float maxApertureSpeed() const;

private:
    char _n9_[1024];                // real size unknown (< 1 KiB); opaque
};

} // namespace N9
} // namespace FCam

#endif
