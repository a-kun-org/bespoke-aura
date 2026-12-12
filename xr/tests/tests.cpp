// Host-side tests for the pure parts of the XR shell. A tiny check macro instead of a framework.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "Bezier.h"
#include "Input.h"
#include "PointerInput.h"
#include "Wall.h"

using namespace xr;
using Type = BespokeXR::PointerEvent::Type;
using Kind = BespokeXR::HitInfo::Kind;

static int sFailures = 0;
static int sChecks = 0;

#define CHECK(cond)                                                                \
   do                                                                              \
   {                                                                               \
      ++sChecks;                                                                   \
      if (!(cond))                                                                 \
      {                                                                            \
         ++sFailures;                                                              \
         std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);               \
      }                                                                            \
   } while (0)

#define CHECK_NEAR(a, b, eps)                                                                                                      \
   do                                                                                                                              \
   {                                                                                                                               \
      ++sChecks;                                                                                                                   \
      if (!(std::fabs((double)(a) - (double)(b)) <= (eps)))                                                                        \
      {                                                                                                                            \
         ++sFailures;                                                                                                              \
         std::printf("FAIL %s:%d: %s = %f, expected %s = %f (+-%g)\n", __FILE__, __LINE__, #a, (double)(a), #b, (double)(b), (double)(eps)); \
      }                                                                                                                            \
   } while (0)

//--- Bezier ---------------------------------------------------------------------------------------------------------
static void TestBezier()
{
   Wall wall;
   wall.mHeight0 = 1.4f;
   Vec3 a = wall.CanvasToWorld(-300, 100);
   Vec3 b = wall.CanvasToWorld(250, 350);
   Bezier3 curve = MakeCableCurve(a, b);

   Vec3 start = EvalBezier(curve, 0), end = EvalBezier(curve, 1);
   CHECK_NEAR(Length(start - a), 0, 1e-5);
   CHECK_NEAR(Length(end - b), 0, 1e-5);

   //the middle is the midpoint of the line, moved towards the user (inward) by 0.1..0.2 m and down
   Vec3 mid = EvalBezier(curve, 0.5f);
   Vec3 lineMid = (a + b) * 0.5f;
   Vec3 off = mid - lineMid;
   Vec3 inward = Normalize(InwardAt(a) + InwardAt(b));
   float bulge = Dot(off, inward);
   CHECK(bulge >= 0.1f - 1e-4f && bulge <= 0.2f + 1e-4f);
   CHECK(off.y < 0);
   //the midpoint is nearer to the user's axis than the wall's chord is
   CHECK(std::sqrt(mid.x * mid.x + mid.z * mid.z) < std::sqrt(lineMid.x * lineMid.x + lineMid.z * lineMid.z));

   //the sag grows with the length and stops at its maximum
   CableShape shape;
   Vec3 near1 = wall.CanvasToWorld(0, 0), near2 = wall.CanvasToWorld(100, 0);
   Vec3 far2 = wall.CanvasToWorld(2000, 0);
   Vec3 n = EvalBezier(MakeCableCurve(near1, near2), 0.5f) - (near1 + near2) * 0.5f;
   Vec3 f = EvalBezier(MakeCableCurve(near1, far2), 0.5f) - (near1 + far2) * 0.5f;
   CHECK(-n.y < -f.y + 1e-6f);
   CHECK(-f.y <= shape.mMaxSag + 1e-4f);

   //a very short cable doesn't blow up
   Bezier3 dot = MakeCableCurve(a, a);
   Vec3 dm = EvalBezier(dot, 0.5f);
   CHECK(std::isfinite(dm.x) && std::isfinite(dm.y) && std::isfinite(dm.z));
}

//--- hysteresis ------------------------------------------------------------------------------------------------------
static void TestHysteresis()
{
   PinchHysteresis h;
   CHECK(!h.Update(0.0f, false));
   CHECK(!h.Update(0.79f, false)); //below the press threshold
   CHECK(h.Update(0.81f, false));
   CHECK(h.Update(0.6f, false)); //between: stays pressed
   CHECK(h.Update(0.51f, false));
   CHECK(!h.Update(0.49f, false));
   CHECK(!h.Update(0.7f, false)); //between: stays released
   CHECK(!h.Update(0.79f, false));
   //ready (pinch-ready pose) presses a bit earlier
   CHECK(h.Update(0.75f, true));
   CHECK(!h.Update(0.2f, true));
   //a value that wobbles around 0.8 gives one press
   PinchHysteresis w;
   int changes = 0;
   bool last = false;
   for (int i = 0; i < 100; ++i)
   {
      bool p = w.Update(0.8f + 0.05f * ((i % 2) ? 1 : -1), false);
      if (p != last)
         ++changes;
      last = p;
   }
   CHECK(changes == 1);
}

//--- value drag ------------------------------------------------------------------------------------------------------
static void TestValueDrag()
{
   //0.25 m for the whole range (plus the dead zone)
   ValueDragParams p;
   p.mDeadZone = 0;
   CHECK_NEAR(ValueDragNormalized(0.5f, 1.0f, 1.0f, p), 0.5, 1e-6);
   CHECK_NEAR(ValueDragNormalized(0.0f, 1.0f, 1.25f, p), 1.0, 1e-6);
   CHECK_NEAR(ValueDragNormalized(1.0f, 1.0f, 0.75f, p), 0.0, 1e-6);
   CHECK_NEAR(ValueDragNormalized(0.5f, 1.0f, 1.05f, p), 0.7, 1e-5); //up increases
   CHECK_NEAR(ValueDragNormalized(0.5f, 1.0f, 0.95f, p), 0.3, 1e-5);
   CHECK_NEAR(ValueDragNormalized(0.9f, 1.0f, 1.5f, p), 1.0, 1e-6); //clamped
   CHECK_NEAR(ValueDragNormalized(0.1f, 1.0f, 0.5f, p), 0.0, 1e-6);
   //a dead zone: nothing for the first mm, then continuous
   ValueDragParams d;
   CHECK_NEAR(ValueDragNormalized(0.5f, 1.0f, 1.004f, d), 0.5, 1e-6);
   CHECK_NEAR(ValueDragNormalized(0.5f, 1.0f, 0.996f, d), 0.5, 1e-6);
   CHECK_NEAR(ValueDragNormalized(0.5f, 1.0f, 1.006f + 0.025f, d), 0.6, 1e-4);
   CHECK_NEAR(ValueDragNormalized(0.5f, 1.0f, 0.994f - 0.025f, d), 0.4, 1e-4);
}

//--- one euro ----------------------------------------------------------------------------------------------------------
static void TestOneEuro()
{
   //a constant signal with jitter is smoothed...
   OneEuro f(1.0f, 0.0f);
   float out = 0, maxDev = 0;
   for (int i = 0; i < 200; ++i)
   {
      float jitter = (i % 2) ? 0.01f : -0.01f;
      out = f.Filter(1.0f + jitter, 1.0f / 72);
      if (i > 50)
         maxDev = std::max(maxDev, std::fabs(out - 1.0f));
   }
   CHECK(maxDev < 0.005f);
   //...and a step is followed (with the speed term, quickly)
   OneEuro g(1.0f, 20.0f);
   float v = 0;
   for (int i = 0; i < 30; ++i)
      v = g.Filter(1.0f, 1.0f / 72);
   CHECK(v > 0.9f);
   //the first sample passes through
   OneEuro h;
   CHECK_NEAR(h.Filter(3.0f, 0.01f), 3.0, 1e-6);
}

//--- the wall -------------------------------------------------------------------------------------------------------------
static void TestWall()
{
   Wall wall;
   wall.mCenterX = 400;
   wall.mCenterY = 300;
   wall.mHeight0 = 1.3f;

   //canvas -> world -> canvas
   const float points[][2] = { { 400, 300 }, { 0, 0 }, { 1200, 800 }, { -1500, 200 }, { 2800, 300 } };
   for (const auto& pt : points)
   {
      Vec3 w = wall.CanvasToWorld(pt[0], pt[1]);
      CHECK_NEAR(std::sqrt(w.x * w.x + w.z * w.z), wall.mRadius, 1e-4);
      float x, y;
      wall.WorldToCanvas(w, x, y);
      CHECK_NEAR(x, pt[0], 0.05);
      CHECK_NEAR(y, pt[1], 0.05);
   }
   //straight ahead is the wall's center column, 0 is -Z
   Vec3 ahead = wall.CanvasToWorld(400, 300);
   CHECK_NEAR(ahead.x, 0, 1e-5);
   CHECK_NEAR(ahead.z, -wall.mRadius, 1e-5);
   //right is +X and a larger canvas x; up is a smaller y
   CHECK(wall.CanvasToWorld(500, 300).x > 0);
   CHECK(wall.CanvasToWorld(400, 200).y > wall.CanvasToWorld(400, 300).y);

   //rays from the inside hit the canvas point they aim at, from anywhere inside
   Vec3 origins[] = { { 0, 1.2f, 0 }, { 0.3f, 1.0f, -0.2f }, { -0.4f, 1.4f, 0.3f } };
   for (const Vec3& origin : origins)
   {
      for (const auto& pt : points)
      {
         if (std::fabs(pt[0] - 400) > 1500)
            continue;
         Vec3 target = wall.CanvasToWorld(pt[0], pt[1]);
         Vec3 dir = Normalize(target - origin);
         float t, x, y;
         Vec3 hit;
         CHECK(wall.Raycast(origin, dir, t, hit, x, y));
         CHECK_NEAR(x, pt[0], 0.1);
         CHECK_NEAR(y, pt[1], 0.1);
         CHECK_NEAR(Length(hit - target), 0, 1e-3);
      }
   }
   //straight up: no hit. from outside the wall: no hit
   float t, x, y;
   Vec3 hit;
   CHECK(!wall.Raycast({ 0, 1, 0 }, { 0, 1, 0 }, t, hit, x, y));
   CHECK(!wall.Raycast({ 0, 1, -3 }, { 0, 0, -1 }, t, hit, x, y));
}

//--- pointer input ------------------------------------------------------------------------------------------------------
struct MockSink : IPointerSink
{
   std::vector<BespokeXR::PointerEvent> mEvents;
   BespokeXR::HitInfo mHit;
   int mBusyFrames{ 0 };
   int mHitTests{ 0 };

   void Inject(const BespokeXR::PointerEvent& e) override { mEvents.push_back(e); }
   bool HitTest(float, float, BespokeXR::HitInfo& out) override
   {
      ++mHitTests;
      if (mBusyFrames > 0)
      {
         --mBusyFrames;
         return false;
      }
      out = mHit;
      return true;
   }
   int Count(Type t) const
   {
      int n = 0;
      for (const auto& e : mEvents)
         n += e.mType == t;
      return n;
   }
};

struct Rig
{
   MockSink mSink;
   PointerInput mInput{ mSink };
   HandSample mHands[2];
   double mTime{ 0 };

   Rig()
   {
      for (HandSample& h : mHands)
         h.mActive = true;
   }
   void Aim(int hand, float x, float y, float height = 1.2f)
   {
      mHands[hand].mHit = true;
      mHands[hand].mCanvasX = x;
      mHands[hand].mCanvasY = y;
      mHands[hand].mPos = Vec3(0.2f, height, -0.2f);
   }
   void Step(int frames = 1)
   {
      for (int i = 0; i < frames; ++i)
      {
         mTime += 1.0 / 72;
         mInput.Update(mTime, mHands);
      }
   }
   //the pinch closes over a few frames, like a hand does
   void Pinch(int hand, float to)
   {
      float from = mHands[hand].mPinch;
      for (int i = 1; i <= 6; ++i)
      {
         mHands[hand].mPinch = from + (to - from) * i / 6;
         Step();
      }
   }
};

static void TestHover()
{
   Rig rig;
   rig.Aim(1, 100, 100);
   rig.Step();
   CHECK(rig.mSink.Count(Type::Move) == 1);
   CHECK_NEAR(rig.mSink.mEvents.back().mX, 100, 1e-4);
   //no further events for a hand that doesn't move; small jitter is dropped
   rig.Step(5);
   rig.Aim(1, 100.3f, 100.2f);
   rig.Step(3);
   CHECK(rig.mSink.Count(Type::Move) == 1);
   rig.Aim(1, 140, 100);
   rig.Step();
   CHECK(rig.mSink.Count(Type::Move) == 2);

   //the hand that moved last owns the hover
   rig.Aim(0, 500, 500);
   rig.Step();
   CHECK_NEAR(rig.mSink.mEvents.back().mX, 500, 1e-4);
   rig.Aim(1, 200, 100);
   rig.Step();
   CHECK_NEAR(rig.mSink.mEvents.back().mX, 200, 1e-4);
}

static void TestClickAndDrag()
{
   Rig rig;
   rig.mSink.mHit.mKind = Kind::Module;
   rig.Aim(1, 300, 200);
   rig.Step(3);
   size_t before = rig.mSink.mEvents.size();
   rig.Pinch(1, 1.0f);
   rig.Step(3);
   CHECK(rig.mSink.Count(Type::Down) == 1);
   CHECK(rig.mInput.Mode() == PointerMode::Mouse);
   CHECK(rig.mInput.ActiveHand() == 1);
   //the Down is at the position from before the pinch, and bespoke's hover was moved there at least a frame earlier
   int downIndex = -1, lastMoveBeforeDown = -1;
   for (size_t i = before; i < rig.mSink.mEvents.size(); ++i)
   {
      if (rig.mSink.mEvents[i].mType == Type::Down && downIndex < 0)
         downIndex = (int)i;
   }
   for (int i = 0; i < downIndex; ++i)
      if (rig.mSink.mEvents[i].mType == Type::Move)
         lastMoveBeforeDown = i;
   CHECK(lastMoveBeforeDown >= 0);
   CHECK_NEAR(rig.mSink.mEvents[downIndex].mX, 300, 1e-4);
   CHECK_NEAR(rig.mSink.mEvents[downIndex].mY, 200, 1e-4);

   //the ray moves by 110 px: the cursor moves with it, relative to where the press started
   rig.Aim(1, 410, 305);
   rig.Step(2);
   CHECK(rig.mSink.Count(Type::Drag) >= 1);
   CHECK_NEAR(rig.mSink.mEvents.back().mX, 410, 1e-3);
   CHECK_NEAR(rig.mSink.mEvents.back().mY, 305, 1e-3);

   //off the wall: the last position stays
   rig.mHands[1].mHit = false;
   rig.Step(3);
   CHECK_NEAR(rig.mSink.mEvents.back().mX, 410, 1e-3);
   CHECK(rig.mSink.Count(Type::Up) == 0);

   //release: Up at the cursor
   rig.Pinch(1, 0.0f);
   CHECK(rig.mSink.Count(Type::Up) == 1);
   CHECK_NEAR(rig.mSink.mEvents.back().mX, 410, 1e-3);
   CHECK(rig.mInput.Mode() == PointerMode::Idle);
   CHECK(rig.mSink.Count(Type::ValueBegin) == 0);
}

//the pinch itself moves the hand: from the moment it starts to close, the cursor stays and the press lands where it was
static void TestPinchShift()
{
   Rig rig;
   rig.mSink.mHit.mKind = Kind::Module;
   rig.Aim(1, 300, 200);
   rig.Step(3);
   rig.mHands[1].mPinch = 0.4f; //starting to close
   rig.Step();
   rig.Aim(1, 312, 208); //and the ray shifts
   size_t moves = rig.mSink.Count(Type::Move);
   rig.Pinch(1, 1.0f);
   rig.Step(3);
   CHECK(rig.mSink.Count(Type::Move) == (int)moves);
   CHECK(rig.mSink.Count(Type::Down) == 1);
   for (const auto& e : rig.mSink.mEvents)
      if (e.mType == Type::Down)
      {
         CHECK_NEAR(e.mX, 300, 1e-4);
         CHECK_NEAR(e.mY, 200, 1e-4);
      }
   //no drag from the shift, the cursor goes with real motion from the shifted position
   CHECK(rig.mSink.Count(Type::Drag) == 0);
   rig.Aim(1, 352, 228);
   rig.Step(2);
   CHECK_NEAR(rig.mSink.mEvents.back().mX, 340, 1e-3);
   CHECK_NEAR(rig.mSink.mEvents.back().mY, 220, 1e-3);
}

static void TestSliderValueDrag()
{
   Rig rig;
   rig.mSink.mHit.mKind = Kind::Slider;
   rig.mSink.mHit.mControl = (const void*)0x1234;
   rig.mSink.mHit.mNormalizedValue = 0.4f;
   rig.mSink.mHit.mControlX = 320;
   rig.mSink.mHit.mControlY = 210;
   rig.Aim(0, 300, 200, 1.20f);
   rig.Step(3);
   rig.Pinch(0, 1.0f);
   rig.Step(2);
   CHECK(rig.mInput.Mode() == PointerMode::ValueDrag);
   CHECK(rig.mSink.Count(Type::ValueBegin) == 1);
   CHECK(rig.mSink.Count(Type::Down) == 0);
   CHECK(rig.mSink.Count(Type::Drag) == 0);

   //the cursor sits at the control while the hand moves
   CursorView view = rig.mInput.GetCursor(0, rig.mHands[0]);
   CHECK(view.mStyle == CursorView::Style::ValueDrag);
   CHECK_NEAR(view.mX, 320, 1e-4);

   //hand up 5 cm (+ dead zone) = +0.2: from 0.4 to 0.6
   rig.Aim(0, 300, 120, 1.20f + 0.05f + 0.006f);
   rig.Step(2);
   const BespokeXR::PointerEvent* last = nullptr;
   for (const auto& e : rig.mSink.mEvents)
      if (e.mType == Type::ValueSet)
         last = &e;
   CHECK(last != nullptr);
   if (last)
   {
      CHECK_NEAR(last->mValue, 0.6, 1e-3);
      CHECK(last->mControl == (const void*)0x1234);
   }
   //the whole way up: clamped
   rig.Aim(0, 300, 0, 1.20f + 0.5f);
   rig.Step(2);
   last = nullptr;
   for (const auto& e : rig.mSink.mEvents)
      if (e.mType == Type::ValueSet)
         last = &e;
   CHECK_NEAR(last->mValue, 1.0, 1e-5);
   //down: decreases
   rig.Aim(0, 300, 500, 1.20f - 0.5f);
   rig.Step(2);
   last = nullptr;
   for (const auto& e : rig.mSink.mEvents)
      if (e.mType == Type::ValueSet)
         last = &e;
   CHECK_NEAR(last->mValue, 0.0, 1e-5);

   rig.Pinch(0, 0.0f);
   CHECK(rig.mSink.Count(Type::ValueEnd) == 1);
   CHECK(rig.mSink.Count(Type::Down) == 0);
   CHECK(rig.mSink.Count(Type::Up) == 0);
   CHECK(rig.mInput.Mode() == PointerMode::Idle);
}

static void TestEmptyPress()
{
   Rig rig;
   rig.mSink.mHit.mKind = Kind::None;
   int ended = 0;
   EmptyPress result;
   rig.mInput.mOnEmptyPressEnd = [&](const EmptyPress& p)
   {
      ++ended;
      result = p;
   };
   rig.Aim(1, 300, 200);
   rig.Step(3);
   rig.Pinch(1, 1.0f);
   CHECK(rig.mInput.Mode() == PointerMode::EmptyHold);
   size_t events = rig.mSink.mEvents.size();
   //held for ~0.7 s, the ray moves 30 px
   rig.Step(50);
   rig.Aim(1, 330, 200);
   rig.Step(5);
   CHECK(rig.mInput.GetEmptyPress().mActive);
   CHECK(rig.mInput.GetEmptyPress().mHeldSeconds > 0.6);
   CHECK_NEAR(rig.mInput.GetEmptyPress().mMovedPixels, 30, 1e-3);
   CHECK_NEAR(rig.mInput.GetEmptyPress().mStartX, 300, 1e-4);
   //no mouse events at all while it's held
   CHECK(rig.mSink.mEvents.size() == events);
   rig.Pinch(1, 0.0f);
   CHECK(ended == 1);
   CHECK(!result.mActive);
   CHECK(result.mHeldSeconds > 0.6);
   CHECK(rig.mSink.Count(Type::Down) == 0);
   CHECK(rig.mSink.Count(Type::Up) == 0);
   CHECK(rig.mSink.Count(Type::Drag) == 0);
}

static void TestActiveHand()
{
   Rig rig;
   rig.mSink.mHit.mKind = Kind::Module;
   rig.Aim(0, 100, 100);
   rig.Aim(1, 600, 400);
   rig.Step(3);
   rig.Pinch(0, 1.0f);
   rig.Step(2);
   CHECK(rig.mInput.ActiveHand() == 0);
   //the other hand pinches: ignored. its moves aren't sent either, and its release isn't a click
   size_t events = rig.mSink.mEvents.size();
   rig.Pinch(1, 1.0f);
   rig.Aim(1, 700, 450);
   rig.Step(3);
   CHECK(rig.mInput.ActiveHand() == 0);
   CHECK(rig.mSink.Count(Type::Down) == 1);
   for (size_t i = events; i < rig.mSink.mEvents.size(); ++i)
      CHECK(rig.mSink.mEvents[i].mType != Type::Move && rig.mSink.mEvents[i].mType != Type::Down);
   rig.Pinch(1, 0.0f);
   CHECK(rig.mSink.Count(Type::Up) == 0);
   //the first hand lets go; the second is open: no press starts
   rig.Pinch(0, 0.0f);
   CHECK(rig.mSink.Count(Type::Up) == 1);
   CHECK(rig.mInput.ActiveHand() == -1);

   //a hand that is lost during the press ends it
   Rig lost;
   lost.mSink.mHit.mKind = Kind::Port;
   lost.Aim(1, 100, 100);
   lost.Step(3);
   lost.Pinch(1, 1.0f);
   lost.Step(2);
   CHECK(lost.mInput.Mode() == PointerMode::Mouse);
   lost.mHands[1].mActive = false;
   lost.Step();
   CHECK(lost.mSink.Count(Type::Up) == 1);
   CHECK(lost.mInput.Mode() == PointerMode::Idle);
}

static void TestBusyHitTest()
{
   Rig rig;
   rig.mSink.mHit.mKind = Kind::Module;
   rig.mSink.mBusyFrames = 4;
   rig.Aim(1, 100, 100);
   rig.Step(3);
   rig.Pinch(1, 1.0f);
   CHECK(rig.mInput.Mode() == PointerMode::Pending || rig.mInput.Mode() == PointerMode::Mouse);
   rig.Step(10);
   CHECK(rig.mInput.Mode() == PointerMode::Mouse);
   CHECK(rig.mSink.Count(Type::Down) == 1);

   //a hit test that never answers gives up
   Rig stuck;
   stuck.mSink.mBusyFrames = 100000;
   stuck.Aim(1, 100, 100);
   stuck.Step(3);
   stuck.Pinch(1, 1.0f);
   stuck.Step(100);
   CHECK(stuck.mInput.Mode() == PointerMode::Idle);
   CHECK(stuck.mSink.Count(Type::Down) == 0);

   //a quick tap that is let go while still waiting still clicks
   Rig tap;
   tap.mSink.mHit.mKind = Kind::Module;
   tap.mSink.mBusyFrames = 1;
   tap.Aim(1, 100, 100);
   tap.Step(3);
   tap.mHands[1].mPinch = 1.0f;
   tap.Step(1);
   tap.mHands[1].mPinch = 0.0f;
   tap.Step(1);
   CHECK(tap.mSink.Count(Type::Down) == 1);
   CHECK(tap.mSink.Count(Type::Up) == 1);
}

static void TestPressWithoutHit()
{
   Rig rig;
   rig.mSink.mHit.mKind = Kind::Module;
   rig.mHands[1].mActive = true; //no wall hit at all
   rig.Step(3);
   rig.Pinch(1, 1.0f);
   rig.Step(3);
   CHECK(rig.mSink.mEvents.empty());
   CHECK(rig.mInput.Mode() == PointerMode::Idle);
}

int main()
{
   TestBezier();
   TestHysteresis();
   TestValueDrag();
   TestOneEuro();
   TestWall();
   TestHover();
   TestClickAndDrag();
   TestPinchShift();
   TestSliderValueDrag();
   TestEmptyPress();
   TestActiveHand();
   TestBusyHitTest();
   TestPressWithoutHit();
   std::printf("%d checks, %d failures\n", sChecks, sFailures);
   return sFailures == 0 ? 0 : 1;
}
