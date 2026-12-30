/////////////////////////////////////////////////////////////////////////////
// Copyright:   (C) 2008-19 Cesar Mauri Loba - CREA Software Systems
// 
//  This program is free software: you can redistribute it and/or modify
//  it under the terms of the GNU General Public License as published by
//  the Free Software Foundation, either version 3 of the License, or
//  (at your option) any later version.
//
//  This program is distributed in the hope that it will be useful,
//  but WITHOUT ANY WARRANTY; without even the implied warranty of
//  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//  GNU General Public License for more details.
//
//  You should have received a copy of the GNU General Public License
//  along with this program.  If not, see <http://www.gnu.org/licenses/>.
/////////////////////////////////////////////////////////////////////////////
//
// Windows implementation notes (community build for issue #45):
//   * Uses the OpenCV 4 C++ VideoCapture API instead of the removed legacy
//     C API (cvCreateCameraCapture) or the unmaintained videoInput code.
//   * Automatically negotiates a high frame rate capture mode, preferring
//     1920x1080@60. Frames are delivered at the native capture resolution;
//     the capture thread feeds them to the tracking pipeline and downscales
//     only the GUI preview (or the tracking frame if adaptive downscaling
//     kicks in because the CPU cannot keep up).
//   * Optional settings file "eviacam-camera.txt" next to eViacam.exe:
//         mode=1920x1080@60      (force requested camera mode)
//         fourcc=MJPG            (MJPG / YUY2 / YUYV / NV12 / auto)
//         backend=dshow          (dshow / msmf / auto)
//         output=320x240         (GUI preview size)
//         adaptive=on            (auto-degrade tracking resolution under load)
//     Environment variables EVIACAM_CAMERA_MODE, EVIACAM_CAMERA_FOURCC,
//     EVIACAM_CAMERA_BACKEND and EVIACAM_CAMERA_OUTPUT override the file.
/////////////////////////////////////////////////////////////////////////////
#include "crvcamera_cv.h"

#if defined(_WIN32)

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dshow.h>
#include <opencv2/opencv.hpp>
#include <opencv2/core/core_c.h>
#include <opencv2/core/types_c.h>
#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
#include "simplelog.h"

#pragma comment(lib, "strmiids.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "uuid.lib")

bool CCameraCV::g_cvInitialized= false;
int CCameraCV::g_numDevices= 0;
char CCameraCV::g_deviceNames[CCameraCV::MAX_CV_DEVICES][CCameraCV::MAX_DEVICE_NAME];

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------
struct CaptureMode {
	int width;
	int height;
	int fps;
};

static std::string TrimCopy(const std::string& s)
{
	size_t b= 0, e= s.size();
	while (b < e && (unsigned char)s[b] <= ' ') ++b;
	while (e > b && (unsigned char)s[e-1] <= ' ') --e;
	return s.substr(b, e-b);
}

static std::string LowerCopy(std::string s)
{
	for (size_t i= 0; i < s.size(); ++i) if (s[i] >= 'A' && s[i] <= 'Z') s[i]= (char)(s[i] - 'A' + 'a');
	return s;
}

static std::string UpperCopy(std::string s)
{
	for (size_t i= 0; i < s.size(); ++i) if (s[i] >= 'a' && s[i] <= 'z') s[i]= (char)(s[i] - 'a' + 'A');
	return s;
}

static std::string GetExeDir()
{
	char buf[MAX_PATH];
	DWORD n= GetModuleFileNameA(NULL, buf, MAX_PATH);
	if (n == 0 || n >= MAX_PATH) return std::string(".");
	std::string s(buf, n);
	size_t p= s.find_last_of("\\/");
	if (p == std::string::npos) return std::string(".");
	return s.substr(0, p);
}

static void CamLog(const char* fmt, ...)
{
	char msg[1024];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(msg, sizeof(msg), fmt, ap);
	va_end(ap);

	SLOG_INFO("eviacam-camera: %s", msg);

	char tmp[MAX_PATH];
	DWORD n= GetTempPathA(MAX_PATH, tmp);
	if (n == 0 || n >= MAX_PATH) return;
	std::string path(tmp, n);
	path+= "eviacam-camera.log";
	FILE* f= fopen(path.c_str(), "a");
	if (!f) return;
	SYSTEMTIME st;
	GetLocalTime(&st);
	fprintf(f, "%04d-%02d-%02d %02d:%02d:%02d  %s\n",
		st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, msg);
	fclose(f);
}

static bool ParseModeToken(const std::string& s, CaptureMode& m)
{
	int w= 0, h= 0, f= 0;
	char sep1= 0, sep2= 0;
	if (sscanf(s.c_str(), " %d %c %d %c %d", &w, &sep1, &h, &sep2, &f) != 5) return false;
	if ((sep1 != 'x' && sep1 != 'X' && sep1 != '*') || sep2 != '@') return false;
	if (w < 160 || w > 3840 || h < 120 || h > 2160 || f < 5 || f > 240) return false;
	m.width= w; m.height= h; m.fps= f;
	return true;
}

static bool ParseSizeToken(const std::string& s, unsigned int& w, unsigned int& h)
{
	int a= 0, b= 0;
	char sep= 0;
	if (sscanf(s.c_str(), " %d %c %d", &a, &sep, &b) != 3) return false;
	if (sep != 'x' && sep != 'X' && sep != '*') return false;
	if (a < 160 || a > 1920 || b < 120 || b > 1080) return false;
	// keep dimensions aligned for the camera window code
	a= (a + 4) & ~7;
	b= (b + 4) & ~7;
	if (a < 160) a= 160;
	if (b < 120) b= 120;
	w= (unsigned int)a; h= (unsigned int)b;
	return true;
}

static unsigned int ParseFourcc(const std::string& v, bool& ok)
{
	std::string u= UpperCopy(TrimCopy(v));
	ok= true;
	if (u == "MJPG" || u == "MJPEG") return cv::VideoWriter::fourcc('M','J','P','G');
	if (u == "YUY2") return cv::VideoWriter::fourcc('Y','U','Y','2');
	if (u == "YUYV") return cv::VideoWriter::fourcc('Y','U','Y','V');
	if (u == "NV12") return cv::VideoWriter::fourcc('N','V','1','2');
	if (u == "AUTO" || u == "DEFAULT" || u == "0" || u == "NONE") return 0;
	ok= false;
	return 0;
}

static std::string FourccName(unsigned int f)
{
	if (f == 0) return std::string("default");
	char s[5];
	s[0]= (char)(f & 0xFF); s[1]= (char)((f >> 8) & 0xFF);
	s[2]= (char)((f >> 16) & 0xFF); s[3]= (char)((f >> 24) & 0xFF); s[4]= 0;
	for (int i= 0; i < 4; ++i) if (s[i] < 32 || s[i] > 126) s[i]= '?';
	return std::string(s);
}

static const char* BackendName(int b)
{
	if (b == cv::CAP_DSHOW) return "DSHOW";
	if (b == cv::CAP_MSMF) return "MSMF";
	return "?";
}

// ---------------------------------------------------------------------------
// Optional user configuration
// ---------------------------------------------------------------------------
struct CameraConfig {
	unsigned int outW, outH;
	bool hasOutput;
	int backend;           // -1 = auto, otherwise cv::CAP_DSHOW / cv::CAP_MSMF
	unsigned int fourcc;   // 0 = try MJPG and YUY2
	bool hasMode;
	bool adaptive;
	double budgetMs;       // 0 = automatic (85% of the frame interval)
	CaptureMode mode;
	CameraConfig()
		: outW(320), outH(240), hasOutput(false), backend(-1), fourcc(0), hasMode(false), adaptive(true), budgetMs(0.0)
	{
		mode.width= 0; mode.height= 0; mode.fps= 0;
	}
};

static void ApplySetting(CameraConfig& cfg, const std::string& key, const std::string& value)
{
	std::string k= LowerCopy(TrimCopy(key));
	std::string v= TrimCopy(value);
	if (k.empty() || v.empty()) return;

	if (k == "mode") {
		CaptureMode m;
		if (ParseModeToken(v, m)) { cfg.hasMode= true; cfg.mode= m; }
		else CamLog("ignoring invalid mode setting '%s'", v.c_str());
	}
	else if (k == "output" || k == "processing" || k == "output_size") {
		unsigned int w, h;
		if (ParseSizeToken(v, w, h)) { cfg.outW= w; cfg.outH= h; cfg.hasOutput= true; }
		else CamLog("ignoring invalid output size setting '%s'", v.c_str());
	}
	else if (k == "fourcc") {
		bool ok;
		unsigned int f= ParseFourcc(v, ok);
		if (ok) cfg.fourcc= f;
		else CamLog("ignoring invalid fourcc setting '%s'", v.c_str());
	}
	else if (k == "backend") {
		std::string lu= LowerCopy(v);
		if (lu == "dshow") cfg.backend= cv::CAP_DSHOW;
		else if (lu == "msmf") cfg.backend= cv::CAP_MSMF;
		else if (lu == "auto") cfg.backend= -1;
		else CamLog("ignoring invalid backend setting '%s'", v.c_str());
	}
	else if (k == "adaptive") {
		std::string lu= LowerCopy(v);
		if (lu == "1" || lu == "on" || lu == "true" || lu == "yes") cfg.adaptive= true;
		else if (lu == "0" || lu == "off" || lu == "false" || lu == "no") cfg.adaptive= false;
		else CamLog("ignoring invalid adaptive setting '%s'", v.c_str());
	}
	else if (k == "budget_ms" || k == "budget") {
		double ms= atof(v.c_str());
		if (ms > 0.0 && ms <= 5000.0) cfg.budgetMs= ms;
		else CamLog("ignoring invalid budget_ms setting '%s'", v.c_str());
	}
	else {
		CamLog("ignoring unknown camera setting '%s'", k.c_str());
	}
}

static CameraConfig LoadCameraConfig()
{
	CameraConfig cfg;
	std::string path= GetExeDir() + "\\eviacam-camera.txt";
	FILE* f= fopen(path.c_str(), "r");
	if (f) {
		char line[512];
		while (fgets(line, sizeof(line), f)) {
			std::string s= TrimCopy(line);
			if (s.empty() || s[0] == ';' || s[0] == '#' || s[0] == '[') continue;
			size_t eq= s.find('=');
			if (eq == std::string::npos) continue;
			ApplySetting(cfg, s.substr(0, eq), s.substr(eq + 1));
		}
		fclose(f);
		CamLog("loaded camera settings from %s", path.c_str());
	}

	const char* env;
	if ((env= getenv("EVIACAM_CAMERA_MODE")) != NULL && *env) ApplySetting(cfg, "mode", env);
	if ((env= getenv("EVIACAM_CAMERA_FOURCC")) != NULL && *env) ApplySetting(cfg, "fourcc", env);
	if ((env= getenv("EVIACAM_CAMERA_BACKEND")) != NULL && *env) ApplySetting(cfg, "backend", env);
	if ((env= getenv("EVIACAM_CAMERA_OUTPUT")) != NULL && *env) ApplySetting(cfg, "output", env);
	if ((env= getenv("EVIACAM_CAMERA_ADAPTIVE")) != NULL && *env) ApplySetting(cfg, "adaptive", env);
	if ((env= getenv("EVIACAM_CAMERA_BUDGET_MS")) != NULL && *env) ApplySetting(cfg, "budget_ms", env);

	return cfg;
}

// ---------------------------------------------------------------------------
// DirectShow device enumeration (used for names / camera selection dialog)
// ---------------------------------------------------------------------------
static bool EnumerateDirectShowDevices(std::vector<std::string>& names)
{
	names.clear();
	HRESULT hrInit= CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
	bool needUninit= SUCCEEDED(hrInit);

	ICreateDevEnum* pDevEnum= NULL;
	HRESULT hr= CoCreateInstance(CLSID_SystemDeviceEnum, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pDevEnum));
	if (SUCCEEDED(hr) && pDevEnum != NULL) {
		IEnumMoniker* pEnum= NULL;
		hr= pDevEnum->CreateClassEnumerator(CLSID_VideoInputDeviceCategory, &pEnum, 0);
		if (hr == S_OK && pEnum != NULL) {
			IMoniker* pMoniker= NULL;
			while (pEnum->Next(1, &pMoniker, NULL) == S_OK) {
				IPropertyBag* pPropBag= NULL;
				hr= pMoniker->BindToStorage(0, 0, IID_IPropertyBag, (void**)&pPropBag);
				if (SUCCEEDED(hr) && pPropBag != NULL) {
					VARIANT var;
					VariantInit(&var);
					hr= pPropBag->Read(L"FriendlyName", &var, 0);
					if (SUCCEEDED(hr) && var.bstrVal != NULL) {
						char buf[512];
						int n= WideCharToMultiByte(CP_ACP, 0, var.bstrVal, -1, buf, sizeof(buf), NULL, NULL);
						if (n > 0) {
							for (char* p= buf; *p; ++p) if ((unsigned char)*p < 32) *p= ' ';
							names.push_back(std::string(buf));
						}
					}
					VariantClear(&var);
					pPropBag->Release();
				}
				pMoniker->Release();
			}
			pEnum->Release();
		}
		pDevEnum->Release();
	}

	if (needUninit) CoUninitialize();
	return !names.empty();
}

int CCameraCV::GetNumDevices()
{
	if (!g_cvInitialized) {
		g_cvInitialized= true;
		std::vector<std::string> names;
		EnumerateDirectShowDevices(names);
		g_numDevices= (int)names.size();
		if (g_numDevices > MAX_CV_DEVICES) g_numDevices= MAX_CV_DEVICES;
		for (int i= 0; i < g_numDevices; ++i) {
			snprintf(g_deviceNames[i], MAX_DEVICE_NAME, " (Id:%d) %s", i, names[i].c_str());
			g_deviceNames[i][MAX_DEVICE_NAME - 1]= 0;
		}
	}
	return g_numDevices;
}

char* CCameraCV::GetDeviceName(unsigned int id)
{
	if ((int)id >= GetNumDevices()) return NULL;
	return g_deviceNames[id];
}

// ---------------------------------------------------------------------------
// Capture implementation
// ---------------------------------------------------------------------------
struct CCameraCV::Impl {
	std::unique_ptr<cv::VideoCapture> cap;
	cv::Mat out;
	IplImage* hdr;
	int outW, outH;
	int backend;
	unsigned int fourcc;
	bool adaptive;
	double budgetMs;
	CaptureMode gotMode;
	double measuredFps;
	Impl() : hdr(NULL), outW(320), outH(240), backend(0), fourcc(0), adaptive(true), budgetMs(0.0), measuredFps(0.0)
	{
		gotMode.width= 0; gotMode.height= 0; gotMode.fps= 0;
	}
	~Impl()
	{
		if (cap) cap->release();
		if (hdr) cvReleaseImageHeader(&hdr);
	}
};

struct Attempt {
	int backend;
	CaptureMode mode;
	unsigned int fourcc;
	bool constrained;
	bool forced;	// mode=... given by the user: accept lower-than-requested fps
	Attempt() : backend(0), fourcc(0), constrained(false), forced(false)
	{
		mode.width= 0; mode.height= 0; mode.fps= 0;
	}
};

static bool TryAttempt(int deviceIndex, const Attempt& a,
	std::unique_ptr<cv::VideoCapture>& capOut, double& measuredFps, int& usedW, int& usedH)
{
	std::unique_ptr<cv::VideoCapture> cap(new cv::VideoCapture());
	try {
		cap->open(deviceIndex, a.backend);
	}
	catch (const std::exception& e) {
		CamLog("open(%d, %s) threw: %s", deviceIndex, BackendName(a.backend), e.what());
		return false;
	}
	catch (...) {
		return false;
	}
	if (!cap->isOpened()) { cap->release(); return false; }

	if (a.constrained) {
		// Order matters for the DirectShow backend: fps first, then the
		// compressed subtype, and width/height last (this triggers the final
		// device reconfiguration with the requested frame rate).
		cap->set(cv::CAP_PROP_FPS, (double)a.mode.fps);
		if (a.fourcc != 0) cap->set(cv::CAP_PROP_FOURCC, (double)a.fourcc);
		cap->set(cv::CAP_PROP_FRAME_WIDTH, (double)a.mode.width);
		cap->set(cv::CAP_PROP_FRAME_HEIGHT, (double)a.mode.height);
	}

	cv::Mat frame;
	// Warm up: the first frames can be black or take long to arrive.
	for (int i= 0; i < 5; ++i) {
		if (!cap->read(frame) || frame.empty()) { cap->release(); return false; }
	}

	auto t0= std::chrono::steady_clock::now();
	int got= 0;
	for (int i= 0; i < 10; ++i) {
		if (!cap->read(frame) || frame.empty()) { cap->release(); return false; }
		++got;
	}
	double elapsed= std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
	measuredFps= (elapsed > 0.0001) ? ((double)got / elapsed) : 0.0;
	usedW= frame.cols;
	usedH= frame.rows;

	if (a.constrained) {
		if (usedW != a.mode.width || usedH != a.mode.height) {
			CamLog("  %s %dx%d@%d %s rejected: got %dx%d",
				BackendName(a.backend), a.mode.width, a.mode.height, a.mode.fps,
				FourccName(a.fourcc).c_str(), usedW, usedH);
			cap->release();
			return false;
		}
		double minFps= (double)a.mode.fps * 0.8;
		if (minFps < 15.0) minFps= 15.0;
		if (a.forced && minFps > 5.0) minFps= 5.0;
		if (measuredFps < minFps) {
			CamLog("  %s %dx%d@%d %s rejected: measured %.1f fps",
				BackendName(a.backend), a.mode.width, a.mode.height, a.mode.fps,
				FourccName(a.fourcc).c_str(), measuredFps);
			cap->release();
			return false;
		}
	}
	else {
		if (measuredFps <= 1.0) { cap->release(); return false; }
	}

	capOut= std::move(cap);
	return true;
}

CCameraCV::CCameraCV(int cameraId, unsigned int width, unsigned int height, float fr)
	: m_pImpl(NULL), m_Id(cameraId), m_Width(width), m_Height(height), m_FrameRate(fr)
{
	if (cameraId >= GetNumDevices()) throw camera_exception("wrong camera id");
	m_pImpl= new Impl();
}

CCameraCV::~CCameraCV(void)
{
	DoClose();
	delete m_pImpl;
	m_pImpl= NULL;
}

bool CCameraCV::DoOpen()
{
	if (m_pImpl == NULL) return false;
	if (m_pImpl->cap && m_pImpl->cap->isOpened()) return true;	// Already opened
	if (m_Id < 0 || m_Id >= GetNumDevices()) return false;

	CameraConfig cfg= LoadCameraConfig();

	int outW= (int)m_Width;
	int outH= (int)m_Height;
	if (outW <= 0) outW= 320;
	if (outH <= 0) outH= 240;
	if (cfg.hasOutput) { outW= (int)cfg.outW; outH= (int)cfg.outH; }
	m_pImpl->outW= outW;
	m_pImpl->outH= outH;
	m_pImpl->adaptive= cfg.adaptive;
	m_pImpl->budgetMs= cfg.budgetMs;

	// Modes to try, in order of preference.
	std::vector<CaptureMode> modes;
	if (cfg.hasMode) modes.push_back(cfg.mode);

	static const CaptureMode autoModes[]= {
		{1920, 1080, 60},
		{1920, 1080, 30},
		{1280,  720, 60},
		{1280,  720, 30},
		{ 640,  480, 60},
		{ 640,  480, 30},
		{ 320,  240, 30}
	};
	for (size_t i= 0; i < sizeof(autoModes)/sizeof(autoModes[0]); ++i) {
		bool dup= false;
		for (size_t j= 0; j < modes.size(); ++j) {
			if (modes[j].width == autoModes[i].width &&
				modes[j].height == autoModes[i].height &&
				modes[j].fps == autoModes[i].fps) { dup= true; break; }
		}
		if (!dup) modes.push_back(autoModes[i]);
	}

	int backends[2];
	int nBackends= 0;
	if (cfg.backend == -1) {
		backends[nBackends++]= cv::CAP_DSHOW;
		backends[nBackends++]= cv::CAP_MSMF;
	}
	else {
		backends[nBackends++]= cfg.backend;
	}

	const unsigned int kMjpg= cv::VideoWriter::fourcc('M','J','P','G');
	const unsigned int kYuy2= cv::VideoWriter::fourcc('Y','U','Y','2');

	std::vector<Attempt> attempts;
	for (int b= 0; b < nBackends; ++b) {
		for (size_t m= 0; m < modes.size(); ++m) {
			Attempt a;
			a.backend= backends[b];
			a.mode= modes[m];
			a.constrained= true;
			// The explicitly configured mode is honoured even if the device only
			// reaches a lower frame rate for it (e.g. 720p@10 on a USB 2.0 link).
			a.forced= cfg.hasMode && m == 0;
			if (cfg.fourcc != 0) {
				a.fourcc= cfg.fourcc;
				attempts.push_back(a);
			}
			else {
				a.fourcc= kMjpg; attempts.push_back(a);
				a.fourcc= kYuy2; attempts.push_back(a);
			}
		}
		// last resort for this backend: let the driver choose its default mode
		Attempt a;
		a.backend= backends[b];
		a.mode.width= 0; a.mode.height= 0; a.mode.fps= 0;
		a.fourcc= 0;
		a.constrained= false;
		attempts.push_back(a);
	}

	CamLog("device %d: negotiating capture mode (preferred 1920x1080@60), preview size %dx%d (tracking uses native resolution, adaptive=%s)", m_Id, outW, outH, cfg.adaptive ? "on" : "off");

	for (size_t i= 0; i < attempts.size(); ++i) {
		const Attempt& a= attempts[i];
		if (a.constrained) {
			CamLog("  trying %s %dx%d@%d fourcc=%s", BackendName(a.backend),
				a.mode.width, a.mode.height, a.mode.fps, FourccName(a.fourcc).c_str());
		}
		else {
			CamLog("  trying %s default mode", BackendName(a.backend));
		}

		std::unique_ptr<cv::VideoCapture> cap;
		double mfps= 0.0;
		int uw= 0, uh= 0;
		bool ok= TryAttempt(m_Id, a, cap, mfps, uw, uh);
		if (!ok) continue;

		m_pImpl->cap= std::move(cap);
		m_pImpl->backend= a.backend;
		m_pImpl->fourcc= a.fourcc;
		m_pImpl->gotMode.width= uw;
		m_pImpl->gotMode.height= uh;
		m_pImpl->gotMode.fps= (int)(mfps + 0.5);
		m_pImpl->measuredFps= mfps;
		m_pImpl->out.release();
		m_pImpl->outW= outW;
		m_pImpl->outH= outH;

		CamLog("selected: backend=%s capture=%dx%d (reported %d fps, measured %.1f fps) fourcc=%s -> preview %dx%d, tracking starts at native %dx%d",
			BackendName(m_pImpl->backend), uw, uh, m_pImpl->gotMode.fps, mfps,
			FourccName(m_pImpl->fourcc).c_str(), outW, outH, uw, uh);
		return true;
	}

	CamLog("ERROR: could not open camera %d with any supported mode", m_Id);
	return false;
}

void CCameraCV::DoClose()
{
	if (m_pImpl && m_pImpl->cap) m_pImpl->cap->release();
}

IplImage* CCameraCV::DoQueryFrame()
{
	Impl* p= m_pImpl;
	if (p == NULL || !p->cap || !p->cap->isOpened()) return NULL;

	cv::Mat frame;
	try {
		if (!p->cap->read(frame) || frame.empty()) return NULL;
	}
	catch (...) {
		return NULL;
	}

	if (frame.channels() == 1) cv::cvtColor(frame, frame, cv::COLOR_GRAY2BGR);
	else if (frame.channels() == 4) cv::cvtColor(frame, frame, cv::COLOR_BGRA2BGR);

	// Keep the full native camera frame here. The capture thread feeds it to
	// the face/tracking pipeline unchanged (unless adaptive downscaling kicks
	// in) and produces a separate small preview for the GUI.
	p->out = frame;

	if (p->hdr == NULL) {
		p->hdr= cvCreateImageHeader(cvSize(p->outW, p->outH), IPL_DEPTH_8U, 3);
		if (p->hdr == NULL) return NULL;
	}
	p->hdr->nChannels= 3;
	p->hdr->depth= IPL_DEPTH_8U;
	p->hdr->width= p->out.cols;
	p->hdr->height= p->out.rows;
	p->hdr->widthStep= (int)p->out.step;
	p->hdr->imageSize= (int)(p->out.step * p->out.rows);
	p->hdr->imageData= (char*)p->out.data;
	p->hdr->imageDataOrigin= p->hdr->imageData;
	p->hdr->origin= 0;
	p->hdr->dataOrder= 0;
	p->hdr->channelSeq[0]= 'B'; p->hdr->channelSeq[1]= 'G'; p->hdr->channelSeq[2]= 'R'; p->hdr->channelSeq[3]= 0;
	p->hdr->colorModel[0]= 'R'; p->hdr->colorModel[1]= 'G'; p->hdr->colorModel[2]= 'B'; p->hdr->colorModel[3]= 0;
	return p->hdr;
}

float CCameraCV::GetNominalFrameRate() const
{
	if (m_pImpl && m_pImpl->measuredFps > 1.0) return (float)m_pImpl->measuredFps;
	return 30.0f;
}

void CCameraCV::GetPreviewSize(int& width, int& height) const
{
	if (m_pImpl) { width= m_pImpl->outW; height= m_pImpl->outH; }
	else { width= 320; height= 240; }
}

bool CCameraCV::GetAdaptiveTracking() const
{
	return m_pImpl ? m_pImpl->adaptive : true;
}

double CCameraCV::GetProcessingBudgetMs() const
{
	return m_pImpl ? m_pImpl->budgetMs : 0.0;
}

#else // !_WIN32

#include <opencv2/core/types.hpp>
#include <opencv2/videoio/videoio_c.h>
#include <sys/timeb.h>
#include <sys/types.h>
#include <stdio.h>
#include <cassert>

bool CCameraCV::g_cvInitialized= false;
int CCameraCV::g_numDevices= 0;
char CCameraCV::g_deviceNames[MAX_CV_DEVICES][50];

CCameraCV::CCameraCV(int cameraId, unsigned int width, unsigned int height, float fr)
{
	if (cameraId>= GetNumDevices()) throw camera_exception("wrong camera id");
	m_Id= cameraId;
	m_Width= width;
	m_Height= height;
	m_FrameRate= fr;
	m_pCvCapture= NULL;
}

CCameraCV::~CCameraCV(void)
{
	Close ();
}

bool CCameraCV::DoOpen ()
{
	if (m_pCvCapture!= NULL) return true;	// Already opened
	m_pCvCapture= cvCreateCameraCapture(m_Id);
	if (m_pCvCapture== NULL) return false;

	// Try to set capture parameters although not always works
	cvSetCaptureProperty( m_pCvCapture, CV_CAP_PROP_FRAME_WIDTH, (double) m_Width );
	cvSetCaptureProperty( m_pCvCapture, CV_CAP_PROP_FRAME_HEIGHT, (double) m_Height );
	cvSetCaptureProperty( m_pCvCapture, CV_CAP_PROP_FPS, (double) m_FrameRate );

	return true;
}

void CCameraCV::DoClose ()
{
	if (m_pCvCapture== NULL) return;	// Already closed
	cvReleaseCapture (&m_pCvCapture);
	m_pCvCapture= NULL;
}

IplImage *CCameraCV::DoQueryFrame()
{
	assert (m_pCvCapture);
	if (m_pCvCapture== NULL) return NULL;

	IplImage *pImage= cvQueryFrame( m_pCvCapture );
	if (pImage== NULL) return NULL;

#if defined(linux)
	pImage->channelSeq[0]= 'B';
	pImage->channelSeq[2]= 'R';
#endif

	return pImage;
}

int CCameraCV::GetNumDevices()
{
	if (!g_cvInitialized) {
		g_cvInitialized= true;

		int i;
		CvCapture* tmpCapture;

		for (i= 0; i < MAX_CV_DEVICES; ++i) {
			tmpCapture= cvCreateCameraCapture (i);
			if (tmpCapture== NULL) break;

			cvReleaseCapture (&tmpCapture);

			sprintf (g_deviceNames[i], "Camera (Id:%d)", i);
		}
		g_numDevices= i;
	}
	return g_numDevices;
}

char* CCameraCV::GetDeviceName (unsigned int id)
{
	if ((int) id >= GetNumDevices()) return NULL;
	return g_deviceNames[id];
}

#endif
