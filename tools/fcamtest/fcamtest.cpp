// fcamtest - checks that the N9's FCam library works with src/fcam/FCamN9.h.
//
//   fcamtest                 auto exposure, then one full-resolution shot
//   fcamtest <us> [gain]     full-resolution shot with a fixed exposure time
//
// Writes /home/user/MyDocs/fcamtest_<n>.jpg and .dng and prints what the
// sensor really did (exposure, gain, frame time).
#include "fcam/FCamN9.h"

#include <cstdio>
#include <csignal>
#include <unistd.h>
#include <dirent.h>
#include <errno.h>
#include <sched.h>
#include <string.h>
#include <sys/resource.h>
#include <cstdlib>
#include <string>

// Layout checks against offsets read from the N9 library (C++98 static assert).
#define CHECK(name, cond) typedef char check_##name[(cond) ? 1 : -1]
#define OFF(T, m) __builtin_offsetof(T, m)
CHECK(image_size, sizeof(FCam::Image) == 44);
CHECK(shot_size, sizeof(FCam::Shot) == 140);
CHECK(shot_exposure, OFF(FCam::Shot, exposure) == 44);
CHECK(shot_wb, OFF(FCam::Shot, whiteBalance) == 56);
CHECK(shot_hist, OFF(FCam::Shot, histogram) == 60);
CHECK(shot_sharp, OFF(FCam::Shot, sharpness) == 84);
CHECK(shot_wanted, OFF(FCam::Shot, wanted) == 96);
CHECK(shot_id, OFF(FCam::Shot, id) == 100);
CHECK(frame_image, OFF(FCam::_Frame, image) == 4);
CHECK(frame_exposure, OFF(FCam::_Frame, exposure) == 72);
CHECK(frame_gain, OFF(FCam::_Frame, gain) == 80);
CHECK(frame_hist, OFF(FCam::_Frame, histogram) == 88);
CHECK(frame_sharp, OFF(FCam::_Frame, sharpness) == 124);
CHECK(frame_tags, OFF(FCam::_Frame, tags_) == 148);
CHECK(sensor_size, sizeof(FCam::N9::Sensor) == 72);

static const char *stage = "start";
static void drainEvents();
static void onAlarm(int)
{
    fprintf(stderr, "TIMEOUT while: %s\n", stage);
    drainEvents();
    _exit(2);
}

static void drainEvents()
{
    FCam::Event e;
    while (FCam::getNextEvent(&e))
        fprintf(stderr, "  FCam event type %d data %d: %s\n", e.type, e.data,
                e.description.c_str());
}

// FCam's daemon threads call themselves "fcam-realtime" and spin until they
// run SCHED_FIFO. Normally the policy framework promotes them (syspart rule);
// report their state and try to promote them ourselves.
static void realtimeThreads()
{
    struct rlimit rl;
    getrlimit(RLIMIT_RTPRIO, &rl);
    fprintf(stderr, "RLIMIT_RTPRIO cur %ld max %ld\n", (long)rl.rlim_cur, (long)rl.rlim_max);
    DIR *d = opendir("/proc/self/task");
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char path[64], comm[32] = "";
        // Kernel 2.6.32 has no /proc/.../comm; the name is in stat as "(name)".
        snprintf(path, sizeof path, "/proc/self/task/%s/stat", e->d_name);
        FILE *f = fopen(path, "r");
        if (!f) continue;
        char line[256] = "";
        if (fgets(line, sizeof line, f)) {
            char *a = strchr(line, '('), *b = strrchr(line, ')');
            if (a && b && b > a && b - a - 1 < (int)sizeof comm) {
                memcpy(comm, a + 1, b - a - 1);
                comm[b - a - 1] = 0;
            }
        }
        fclose(f);
        int tid = atoi(e->d_name);
        int pol = sched_getscheduler(tid);
        if (strcmp(comm, "fcam-realtime") == 0 && pol != SCHED_FIFO) {
            struct sched_param sp;
            sp.sched_priority = 1;
            int r = sched_setscheduler(tid, SCHED_FIFO, &sp);
            fprintf(stderr, "thread %d %s: policy %d -> SCHED_FIFO %s\n", tid, comm, pol,
                    r == 0 ? "ok" : strerror(errno));
        } else {
            fprintf(stderr, "thread %d %s: policy %d\n", tid, comm, pol);
        }
    }
    closedir(d);
}

static void report(const char *what, const FCam::Frame &f)
{
    FCam::Image img = f.image();
    fprintf(stderr, "%s: %ux%u fmt %d | exposure %d us (wanted %d), gain %.2f (wanted %.2f), "
            "frameTime %d us, wb %d K\n", what, img.width(), img.height(), (int)img.type(),
            f.exposure(), f.shot().exposure, f.gain(), f.shot().gain, f.frameTime(),
            f.whiteBalance());
}

int main(int argc, char **argv)
{
    int fixedExposure = argc > 1 ? atoi(argv[1]) : 0;
    float fixedGain = argc > 2 ? (float)atof(argv[2]) : 0.0f;

    FCam::N9::Sensor *sensor = new FCam::N9::Sensor;
    FCam::N9::Lens *n9lens = new FCam::N9::Lens;
    FCam::Sensor *s = sensor;   // call through the base class: always via the vtable
    FCam::Lens *lens = n9lens;
    s->attach(n9lens);
    signal(SIGALRM, onAlarm);

    fprintf(stderr, "sensor: exposure %d..%d us, frame time %d..%d us, gain %.2f..%.2f\n",
            s->minExposure(), s->maxExposure(), s->minFrameTime(), s->maxFrameTime(),
            s->minGain(), s->maxGain());
    FCam::Size mn = s->minImageSize(), mx = s->maxImageSize();
    fprintf(stderr, "sensor: image %dx%d .. %dx%d\n", mn.width, mn.height, mx.width, mx.height);
    fprintf(stderr, "lens: focus %.2f (far) .. %.2f (near) diopters, now %.2f\n",
            lens->farFocus(), lens->nearFocus(), lens->getFocus());
    drainEvents();

    stage = "initialize";
    alarm(15);
    int rc = s->initialize(0);
    alarm(0);
    fprintf(stderr, "initialize -> %d\n", rc);
    drainEvents();
    usleep(300000);
    realtimeThreads();
    if (rc != 0)
        return 1;

    // Viewfinder-sized stream with FCam's own auto exposure / white balance.
    FCam::Shot vf;
    vf.exposure = 33000;
    vf.gain = 1.0f;
    vf.frameTime = 33333;
    vf.whiteBalance = 5000;
    vf.image = FCam::Image(640, 480, FCam::UYVY);
    vf.histogram.enabled = true;
    vf.histogram.region = FCam::Rect(0, 0, 640, 480);
    vf.sharpness.enabled = true;
    vf.sharpness.size = FCam::Size(16, 12);
    lens->setFocus(lens->farFocus());

    stage = "first viewfinder frame";
    alarm(15);
    s->stream(vf);
    FCam::Frame f;
    for (int i = 0; i < 40; i++) {
        f = s->getFrame();
        alarm(15);
        stage = "viewfinder frames";
        if (!f.valid()) {
            fprintf(stderr, "frame %d invalid\n", i);
            drainEvents();
            continue;
        }
        FCam::autoExpose(&vf, f, s->maxGain(), 125000);
        FCam::autoWhiteBalance(&vf, f);
        s->stream(vf);
        if (i % 10 == 0 || i == 39) {
            char what[32];
            snprintf(what, sizeof what, "stream %d", i);
            report(what, f);
        }
    }
    stage = "stopping the stream";
    s->stopStreaming();
    while (s->framesPending()) s->getFrame();
    drainEvents();

    // One full-resolution shot.
    FCam::Shot full = vf;
    full.histogram.enabled = false;
    full.sharpness.enabled = false;
    full.image = FCam::Image(mx.width, mx.height, FCam::RAW);
    if (fixedExposure > 0) {
        full.exposure = fixedExposure;
        full.frameTime = fixedExposure + 1000;
    }
    if (fixedGain > 0.0f)
        full.gain = fixedGain;
    stage = "full-resolution frame";
    alarm(20);
    s->capture(full);
    f = s->getFrame();
    alarm(0);
    if (!f.valid()) {
        fprintf(stderr, "full frame invalid\n");
        drainEvents();
        return 1;
    }
    report("full", f);

    char base[96];
    for (int n = 1; n < 1000; n++) {
        snprintf(base, sizeof base, "/home/user/MyDocs/fcamtest_%d", n);
        std::string probe = std::string(base) + ".jpg";
        FILE *t = fopen(probe.c_str(), "r");
        if (!t) break;
        fclose(t);
    }
    stage = "saving";
    alarm(60);
    FCam::saveDNG(f, std::string(base) + ".dng");
    FCam::saveJPEG(f, std::string(base) + ".jpg", 92);
    fprintf(stderr, "saved %s.jpg and .dng\n", base);
    drainEvents();

    s->stop();
    return 0;
}
