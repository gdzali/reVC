// Remote frame rate test for the PS5 title (REVC_TOUR=1 in revc_env.txt): once
// the player has control it stands, walks and drives in quiet and busy places
// by itself, and logs the frame times of each stop.
#ifdef REVC_PS5_TITLE

#include "common.h"
#include "main.h"
#include "platform.h"
#include "Automobile.h"
#include "Camera.h"
#include "CarCtrl.h"
#include "Clock.h"
#include "CutsceneMgr.h"
#include "Frontend.h"
#include "Hud.h"
#include "ModelIndices.h"
#include "Pad.h"
#include "PathFind.h"
#include "PlayerPed.h"
#include "Pools.h"
#include "RwHelper.h"
#include "Streaming.h"
#include "Text.h"
#include "Timer.h"
#include "Weather.h"
#include "World.h"

#include <algorithm>
#include <stdlib.h>

enum { STAND, WALK, DRIVE };

struct TourStop {
	const char *name;
	float x, y;	// 0, 0: stay
	int hour, weather, what;
	bool onePass;	// without the PS2 alpha test, which draws see-through things twice
};

static const TourStop stops[] = {
	{ "start, standing", 0.0f, 0.0f, 12, WEATHER_SUNNY, STAND },
	{ "start, walking", 0.0f, 0.0f, 12, WEATHER_SUNNY, WALK },
	{ "Ocean Drive, day, walking", 460.0f, -600.0f, 13, WEATHER_SUNNY, WALK },
	{ "Ocean View, night, walking", 235.0f, -1275.0f, 22, WEATHER_CLOUDY, WALK },
	{ "North Point Mall, walking", 460.0f, 1030.0f, 16, WEATHER_SUNNY, WALK },
	{ "Little Havana, walking", -1000.0f, -550.0f, 12, WEATHER_SUNNY, WALK },
	{ "Downtown, night, rain, walking", -650.0f, 900.0f, 21, WEATHER_RAINY, WALK },
	{ "Ocean Drive, day, driving", 460.0f, -600.0f, 13, WEATHER_SUNNY, DRIVE },
	{ "Downtown, night, rain, driving", -650.0f, 900.0f, 21, WEATHER_RAINY, DRIVE },
	{ "Ocean Drive, driving, one pass", 460.0f, -600.0f, 13, WEATHER_SUNNY, DRIVE, true },
	{ "Downtown, driving, one pass", -650.0f, 900.0f, 21, WEATHER_RAINY, DRIVE, true },
};

#define SETTLE_MS 6000.0
static float frameMs[16384];
static bool photos;
static int numFrames, stop = -2;
volatile int ps5TourStop = -1;	// for the video's captions
static double stopStart, lastFrame, controlSince;
static CVehicle *tourCar;

static void
Report(const TourStop &s)
{
	if(numFrames < 2)
		return;
	std::sort(frameMs, frameMs + numFrames);
	double sum = 0.0, slow = 0.0;
	int over60 = 0, over30 = 0;
	for(int i = 0; i < numFrames; i++){
		sum += frameMs[i];
		over60 += frameMs[i] > 16.9f;
		over30 += frameMs[i] > 33.5f;
	}
	int worst = Max(1, numFrames/100);
	for(int i = 0; i < worst; i++)
		slow += frameMs[numFrames-1 - i];
	CVector p = FindPlayerCoors();
	printf("tour: %-32s avg %5.1f fps, 1%% low %5.1f fps, worst %5.1f ms, frames over 16.9 ms %4.1f%%, over 33.5 ms %4.1f%% (%d frames, at %.0f %.0f)\n",
		s.name, 1000.0*numFrames/sum, 1000.0*worst/slow, frameMs[numFrames-1],
		100.0*over60/numFrames, 100.0*over30/numFrames, numFrames, p.x, p.y);
}

static void
Begin(const TourStop &s)
{
	CPlayerPed *ped = FindPlayerPed();
	CClock::SetGameClock(s.hour, 0);
	CWeather::ForceWeatherNow(s.weather);
	if(s.x != 0.0f || s.y != 0.0f){
		CVector want(s.x, s.y, 10.0f);
		int node = ThePaths.FindNodeClosestToCoors(want, s.what == DRIVE ? PATH_CAR : PATH_PED, 999999.9f);
		if(node >= 0){
			CVector pos = ThePaths.m_pathNodes[node].GetPosition();
			CTimer::Suspend();
			CStreaming::LoadScene(pos);
			if(s.what == DRIVE){
				CStreaming::RequestModel(MI_ADMIRAL, STREAMFLAGS_DONT_REMOVE);
				CStreaming::LoadAllRequestedModels(false);
			}
			CTimer::Resume();
			pos.z += 1.5f;
			if(tourCar)
				tourCar->Teleport(pos);
			else
				ped->Teleport(pos);
			if(s.what == DRIVE){
				if(tourCar == nil && CStreaming::HasModelLoaded(MI_ADMIRAL)){
					tourCar = new CAutomobile(MI_ADMIRAL, MISSION_VEHICLE);
					tourCar->SetPosition(pos);
					tourCar->SetOrientation(0.0f, 0.0f, 0.0f);
					tourCar->bEngineOn = true;
					CWorld::Add(tourCar);
					ped->SetObjective(OBJECTIVE_ENTER_CAR_AS_DRIVER, tourCar);
					ped->WarpPedIntoCar(tourCar);
				}
				if(tourCar){
					// the traffic's own driver steers
					tourCar->SetStatus(STATUS_PHYSICS);
					CCarCtrl::JoinCarWithRoadSystem(tourCar);
					tourCar->AutoPilot.m_nCarMission = MISSION_CRUISE;
					tourCar->AutoPilot.m_nCruiseSpeed = 25;
					tourCar->AutoPilot.m_nAntiReverseTimer = CTimer::GetTimeInMilliseconds();
					tourCar->bEngineOn = true;
				}
			}
			TheCamera.SetCameraDirectlyBehindForFollowPed_CamOnAString();
		}
	}
	printf("tour: now at \"%s\"\n", s.name);
}

// REVC_TOUR=3: shows texts with button icons and the menu pages one after the
// other, to check a translation on pictures
static const struct {
	const char *help, *message;
	int menu;
} texts[] = {
	{ "HELP4_A", "BUYGARS", -1 },
	{ "HELP5_A", nil, -1 },
	{ "HELP6_C", nil, -1 },
	{ "HELP2_A", nil, -1 },
	{ "HELP7_A", nil, -1 },
	{ "HELP8_A", nil, -1 },
	{ nil, nil, MENUPAGE_PAUSE_MENU },
	{ nil, nil, MENUPAGE_OPTIONS },
	{ nil, nil, MENUPAGE_CONTROLLER_PC },
	{ nil, nil, MENUPAGE_KEYBOARD_CONTROLS },
	{ nil, nil, MENUPAGE_SOUND_SETTINGS },
	{ nil, nil, MENUPAGE_DISPLAY_SETTINGS },
#ifdef GRAPHICS_MENU_OPTIONS
	{ nil, nil, MENUPAGE_GRAPHICS_SETTINGS },
#endif
	{ nil, nil, MENUPAGE_LANGUAGE_SETTINGS },
	{ nil, nil, MENUPAGE_STATS },
	{ nil, nil, MENUPAGE_BRIEFS },
	{ nil, nil, MENUPAGE_MAP },
};

static void
TextFrame(void)
{
	static int n = -1;
	static double next;
	double now = psTimer();
	if(n < 0){
		if(FindPlayerPed() == nil || CCutsceneMgr::IsRunning() || CPad::GetPad(0)->ArePlayerControlsDisabled() ||
		   TheCamera.m_WideScreenOn || CTimer::GetTimeInMilliseconds() < 20000)
			next = now + 5000.0;
	}
	if(now < next || n >= (int)ARRAY_SIZE(texts))
		return;
	if(++n == (int)ARRAY_SIZE(texts)){
		printf("tour: done\n");
		return;
	}
	next = now + 5000.0;
	if(texts[n].help)
		CHud::SetHelpMessage(TheText.Get(texts[n].help), true);
	if(texts[n].message)
		CHud::SetMessage(TheText.Get(texts[n].message));
	if(texts[n].menu >= 0){
		if(!FrontEndMenuManager.m_bMenuActive)
			FrontEndMenuManager.RequestFrontEndStartUp();
		else{
			FrontEndMenuManager.m_nCurrScreen = texts[n].menu;
			FrontEndMenuManager.m_nCurrOption = 0;
		}
	}
	printf("tour: text %d %s menu page %d\n", n, texts[n].help ? texts[n].help : "-", texts[n].menu);
}

// After each shown frame
void
PS5_TourFrame(void)
{
	static int showTexts = -1;
	if(showTexts < 0){
		const char *e = getenv("REVC_TOUR");
		showTexts = e && e[0] == '3';
	}
	if(showTexts){
		TextFrame();
		return;
	}
	if(stop == -2){
		const char *e = getenv("REVC_TOUR");
		photos = e && e[0] == '2';	// no HUD, for pictures
		stop = e && (e[0] == '1' || photos) ? -1 : (int)ARRAY_SIZE(stops);
	}
	if(stop >= (int)ARRAY_SIZE(stops))
		return;
	double now = psTimer();
	double ms = now - lastFrame;
	lastFrame = now;
	CPlayerPed *ped = FindPlayerPed();
	if(stop < 0){
		// the player has had control for five seconds
		if(ped == nil || CCutsceneMgr::IsRunning() || CPad::GetPad(0)->ArePlayerControlsDisabled() || TheCamera.m_WideScreenOn ||
		   FrontEndMenuManager.m_bMenuActive || CTimer::GetTimeInMilliseconds() < 20000)
			controlSince = now;
		if(now - controlSince < 5000.0)
			return;
	}else{
		if(ped)
			ped->m_fHealth = 100.0f;
		if(tourCar)
			tourCar->m_fHealth = 1000.0f;
		double t = now - stopStart;
		if(t > SETTLE_MS && numFrames < (int)ARRAY_SIZE(frameMs))
			frameMs[numFrames++] = ms;
		if(t < SETTLE_MS + (stops[stop].what == DRIVE ? 40000.0 : 15000.0))
			return;
		Report(stops[stop]);
	}
	if(photos)
		CHud::m_Wants_To_Draw_Hud = false;
	numFrames = 0;
	static bool twoPass = gPS2alphaTest;
	if(++stop < (int)ARRAY_SIZE(stops)){
		gPS2alphaTest = twoPass && !stops[stop].onePass;
		Begin(stops[stop]);
	}else{
		gPS2alphaTest = twoPass;
		printf("tour: done\n");
	}
	ps5TourStop = stop;
	stopStart = lastFrame = psTimer();
}

// Left stick forward, the camera slowly turning: he walks in wide circles
void
PS5_TourInput(CControllerState &state)
{
	if(stop < 0 || stop >= (int)ARRAY_SIZE(stops) || stops[stop].what != WALK)
		return;
	state.LeftStickY = -128;
	state.RightStickX = 30;
}

#endif
