// Host-side tests for the pure parts of the XR shell. A tiny check macro instead of a framework.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "Bezier.h"
#include "Input.h"
#include "MenuLogic.h"
#include "PalmMenu.h"
#include "PointerInput.h"
#include "TagAlong.h"
#include "UiPointer.h"
#include "UiTypes.h"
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


//--- the wall with a yaw (recentre) -----------------------------------------------------------------------------------
static void TestWallYaw()
{
   Wall wall;
   wall.mCenterX = 400;
   wall.mCenterY = 300;
   wall.mHeight0 = 1.3f;
   wall.mYaw = 0.5f; //the middle of the canvas is 0.5 rad (29 degrees) to the right of -Z

   Vec3 middle = wall.CanvasToWorld(400, 300);
   CHECK_NEAR(middle.x, wall.mRadius * std::sin(0.5f), 1e-5);
   CHECK_NEAR(middle.z, -wall.mRadius * std::cos(0.5f), 1e-5);
   CHECK_NEAR(YawOf(Normalize(middle)), 0.5, 1e-5);

   const float points[][2] = { { 400, 300 }, { 0, 0 }, { 1200, 800 }, { -1500, 200 }, { 2000, 300 }, { -2500, 100 } };
   for (const auto& pt : points)
   {
      Vec3 w = wall.CanvasToWorld(pt[0], pt[1]);
      float x, y;
      wall.WorldToCanvas(w, x, y);
      CHECK_NEAR(x, pt[0], 0.1);
      CHECK_NEAR(y, pt[1], 0.1);
   }

   //a ray along the gaze of that direction hits the middle
   float t, x, y;
   Vec3 hit;
   CHECK(wall.Raycast({ 0, 1.3f, 0 }, Normalize(Vec3(std::sin(0.5f), 0, -std::cos(0.5f))), t, hit, x, y));
   CHECK_NEAR(x, 400, 0.1);
   CHECK_NEAR(y, 300, 0.1);
}

//--- tag-along bar --------------------------------------------------------------------------------------------------
static void TestTagAlong()
{
   TagAlong tag;
   float headYaw = 0.3f, headPitch = 0.05f;
   tag.Update(headYaw, headPitch, 0.0138f); //the first update places it
   CHECK_NEAR(tag.Yaw(), headYaw, 1e-6);
   CHECK_NEAR(tag.Pitch(), headPitch - 15.0f * kDegToRad, 1e-6);

   //0.8 m away from the head, in that direction
   Vec3 head(0.1f, 1.6f, -0.2f);
   Vec3 position = tag.Position(head);
   CHECK_NEAR(Length(position - head), 0.8, 1e-5);
   CHECK_NEAR(YawOf(Normalize(position - head)), tag.Yaw(), 1e-5);
   CHECK_NEAR(PitchOf(Normalize(position - head)), tag.Pitch(), 1e-5);

   //the bar (6 cm high) seen from there, 15 degrees under the gaze: all of it in the vertical field of view of +-17.5 degrees
   float bottomEdge = 15.0f + std::atan(0.03f / 0.8f) / kDegToRad;
   CHECK(bottomEdge < 17.5f);
   CHECK(15.0f - std::atan(0.03f / 0.8f) / kDegToRad > 0);

   //the head turns 10 degrees: nothing moves, however long
   for (int i = 0; i < 300; ++i)
      tag.Update(headYaw + 10.0f * kDegToRad, headPitch, 0.0138f);
   CHECK_NEAR(tag.Yaw(), headYaw, 1e-6);
   CHECK(!tag.IsFollowing());

   //20 degrees: it follows after the head, smoothly (never away from it), and stops near it
   float headNow = headYaw + 20.0f * kDegToRad;
   float previous = tag.Yaw();
   bool started = false;
   for (int i = 0; i < 600; ++i)
   {
      tag.Update(headNow, headPitch, 0.0138f);
      CHECK(tag.Yaw() >= previous - 1e-6f);
      CHECK(tag.Yaw() <= headNow + 1e-6f);
      started |= tag.Yaw() > previous + 1e-6f;
      previous = tag.Yaw();
   }
   CHECK(started);
   CHECK(!tag.IsFollowing());
   CHECK(std::fabs(headNow - tag.Yaw()) < 2.1f * kDegToRad);
   //it is on its way after a short time, not there yet
   TagAlong slow;
   slow.Update(0, 0, 0.0138f);
   for (int i = 0; i < 5; ++i)
      slow.Update(40.0f * kDegToRad, 0, 0.0138f);
   CHECK(slow.Yaw() > 0 && slow.Yaw() < 10.0f * kDegToRad);

   //the shortest way round, across +-180 degrees
   TagAlong wrap;
   wrap.Update(170.0f * kDegToRad, 0, 0.0138f);
   for (int i = 0; i < 20; ++i)
      wrap.Update(-170.0f * kDegToRad + 0.0f, 0, 0.0138f);
   CHECK(std::fabs(WrapAngle(wrap.Yaw() - 170.0f * kDegToRad)) < 40.0f * kDegToRad); //went through 180, not through 0
   CHECK(std::fabs(wrap.Yaw()) > 150.0f * kDegToRad);

   //pitch: a few degrees is ignored, much more is followed, slower than the yaw
   TagAlong pitch;
   pitch.Update(0, 0, 0.0138f);
   float home = pitch.Pitch();
   for (int i = 0; i < 300; ++i)
      pitch.Update(0, 6.0f * kDegToRad, 0.0138f);
   CHECK_NEAR(pitch.Pitch(), home, 1e-6);
   for (int i = 0; i < 20; ++i)
      pitch.Update(0, 30.0f * kDegToRad, 0.0138f);
   CHECK(pitch.Pitch() > home);
   CHECK(pitch.Pitch() < 30.0f * kDegToRad - 15.0f * kDegToRad); //not there yet
   for (int i = 0; i < 1000; ++i)
      pitch.Update(0, 30.0f * kDegToRad, 0.0138f);
   CHECK(std::fabs((30.0f - 15.0f) * kDegToRad - pitch.Pitch()) < 2.1f * kDegToRad);
}

//--- the menu on the back of the hand ----------------------------------------------------------------------------------
static void TestBackOfHand()
{
   //the angle: back of the hand towards the head is 0, the palm towards the head is 180
   CHECK_NEAR(BackOfHandAngleDeg({ 0, 0, 1 }, { 0, 0, 2 }), 0, 1e-3);
   CHECK_NEAR(BackOfHandAngleDeg({ 0, 0, 1 }, { 0, 0, -2 }), 180, 1e-3);
   CHECK_NEAR(BackOfHandAngleDeg({ 1, 0, 0 }, { 0, 3, 0 }), 90, 1e-3);

   BackOfHandDetector detector;
   double t = 0;
   //facing the head, but it has to hold for 0.2 s
   CHECK(!detector.Update(t, true, 20));
   t += 0.1;
   CHECK(!detector.Update(t, true, 20));
   t += 0.11;
   CHECK(detector.Update(t, true, 20));
   //hysteresis: still shown between 40 and 60 degrees, hidden over 60
   t += 0.05;
   CHECK(detector.Update(t, true, 50));
   CHECK(detector.Update(t, true, 59));
   CHECK(!detector.Update(t, true, 61));
   //and it takes less than 40 again (and the wait) to come back
   t += 0.05;
   CHECK(!detector.Update(t, true, 50));
   t += 0.3;
   CHECK(!detector.Update(t, true, 50));
   CHECK(!detector.Update(t, true, 30));
   t += 0.25;
   CHECK(detector.Update(t, true, 30));

   //the hand lost: gone at once
   CHECK(!detector.Update(t, false, 0));
   t += 0.01;
   CHECK(!detector.Update(t, true, 10)); //and the wait starts again
   t += 0.25;
   CHECK(detector.Update(t, true, 10));

   //a flicker below the wait never shows it
   BackOfHandDetector flicker;
   t = 0;
   for (int i = 0; i < 20; ++i)
   {
      CHECK(!flicker.Update(t, true, 10));
      t += 0.1;
      CHECK(!flicker.Update(t, true, 80));
      t += 0.05;
   }
}

//--- the radial menu, the long press, pages ---------------------------------------------------------------------------
static void TestRadialSectors()
{
   //8 sectors: 0 is straight up, going clockwise (dy is up)
   CHECK(RadialSectorAt(0, 1, 8, 0.2f, 1.0f) == 0);
   CHECK(RadialSectorAt(0, 0.5f, 8, 0.2f, 1.0f) == 0);
   CHECK(RadialSectorAt(0.5f, 0, 8, 0.2f, 1.0f) == 2);
   CHECK(RadialSectorAt(0, -0.5f, 8, 0.2f, 1.0f) == 4);
   CHECK(RadialSectorAt(-0.5f, 0, 8, 0.2f, 1.0f) == 6);
   CHECK(RadialSectorAt(0.35f, 0.35f, 8, 0.2f, 1.0f) == 1); //45 degrees
   //the borders are 22.5 degrees from the middle
   float r = 0.5f;
   CHECK(RadialSectorAt(r * std::sin(20 * kDegToRad), r * std::cos(20 * kDegToRad), 8, 0.2f, 1.0f) == 0);
   CHECK(RadialSectorAt(r * std::sin(25 * kDegToRad), r * std::cos(25 * kDegToRad), 8, 0.2f, 1.0f) == 1);
   CHECK(RadialSectorAt(r * std::sin(-20 * kDegToRad), r * std::cos(-20 * kDegToRad), 8, 0.2f, 1.0f) == 0); //just left of up
   CHECK(RadialSectorAt(r * std::sin(-25 * kDegToRad), r * std::cos(-25 * kDegToRad), 8, 0.2f, 1.0f) == 7);
   //the hole in the middle and outside of the ring
   CHECK(RadialSectorAt(0.05f, 0.05f, 8, 0.2f, 1.0f) == -1);
   CHECK(RadialSectorAt(0, 1.5f, 8, 0.2f, 1.0f) == -1);
   CHECK(RadialSectorAt(0, 0.5f, 0, 0.2f, 1.0f) == -1);
   //every sector's middle is in that sector, for any count
   for (int count = 1; count <= 12; ++count)
   {
      for (int i = 0; i < count; ++i)
      {
         float angle = SectorCenterRad(i, count);
         CHECK(RadialSectorAt(0.6f * std::sin(angle), 0.6f * std::cos(angle), count, 0.2f, 1.0f) == i);
      }
   }
   //7 sectors (the categories): 51.4 degrees each
   CHECK(RadialSectorAt(0.5f * std::sin(90 * kDegToRad), 0.5f * std::cos(90 * kDegToRad), 7, 0.2f, 1.0f) == 2); //90 is nearest to 102.9 (sector 2)

   //pages
   CHECK(PageCount(0, 12) == 1);
   CHECK(PageCount(12, 12) == 1);
   CHECK(PageCount(13, 12) == 2);
   CHECK(PageCount(80, 12) == 7);
   CHECK(ClampPage(-1, 30, 12) == 0);
   CHECK(ClampPage(5, 30, 12) == 2);
}

static void TestLongPressDetector()
{
   LongPressDetector detector;
   EmptyPress press;
   press.mActive = true;
   //held 0.5 s: not yet
   press.mHeldSeconds = 0.5;
   CHECK(!detector.Update(press));
   CHECK_NEAR(detector.Progress(), 0.5 / 0.6, 1e-5);
   //0.6 s and still: it fires, once
   press.mHeldSeconds = 0.6;
   CHECK(detector.Update(press));
   press.mHeldSeconds = 0.9;
   CHECK(!detector.Update(press));
   CHECK_NEAR(detector.Progress(), 1.0, 1e-6);
   //let go, and the next press can fire again
   press.mActive = false;
   CHECK(!detector.Update(press));
   CHECK_NEAR(detector.Progress(), 0, 1e-6);
   press.mActive = true;
   press.mHeldSeconds = 0.1;
   press.mMovedPixels = 0;
   CHECK(!detector.Update(press));
   press.mHeldSeconds = 0.7;
   CHECK(detector.Update(press));

   //moved 15 px or more before it was long enough: never (until it is let go)
   LongPressDetector moved;
   press = EmptyPress();
   press.mActive = true;
   press.mHeldSeconds = 0.3;
   press.mMovedPixels = 14.9f;
   CHECK(!moved.Update(press));
   CHECK(moved.Progress() > 0);
   press.mMovedPixels = 15.0f;
   CHECK(!moved.Update(press));
   CHECK(moved.IsCancelled());
   CHECK_NEAR(moved.Progress(), 0, 1e-6);
   press.mHeldSeconds = 1.5;
   press.mMovedPixels = 2.0f; //back where it was
   CHECK(!moved.Update(press));
   press.mActive = false;
   moved.Update(press);
   CHECK(!moved.IsCancelled());

   //just under 15 px is fine
   LongPressDetector still;
   press = EmptyPress();
   press.mActive = true;
   press.mHeldSeconds = 0.61;
   press.mMovedPixels = 14.0f;
   CHECK(still.Update(press));
}

//--- the shell's panels -----------------------------------------------------------------------------------------------
//a panel 0.4 x 0.2 m (400 x 200 px) one metre in front of the origin, facing it
static UiPanelModel MakePanel(int id, float z = -1.0f)
{
   UiPanelModel p;
   p.mId = id;
   p.mCenter = Vec3(0, 0, z);
   p.mRight = Vec3(1, 0, 0);
   p.mUp = Vec3(0, 1, 0);
   p.mWidth = 0.4f;
   p.mHeight = 0.2f;
   p.mPixelsPerMeter = 1000.0f;
   UiButton a;
   a.mId = 1;
   a.mX = 20;
   a.mY = 50;
   a.mW = 150;
   a.mH = 100;
   UiButton b = a;
   b.mId = 2;
   b.mX = 230;
   p.mButtons = { a, b };
   return p;
}

static void TestUiPanel()
{
   UiPanelModel p = MakePanel(7);
   CHECK(p.WidthPx() == 400 && p.HeightPx() == 200);
   CHECK_NEAR(Dot(p.Normal(), Vec3(0, 0, 1)), 1, 1e-6); //faces the origin (+Z)

   float t, px, py;
   CHECK(RayHitsPanel(p, { 0, 0, 0 }, { 0, 0, -1 }, t, px, py));
   CHECK_NEAR(t, 1, 1e-5);
   CHECK_NEAR(px, 200, 1e-3);
   CHECK_NEAR(py, 100, 1e-3);
   //up in the world is up on the panel (smaller y); right is right
   CHECK(RayHitsPanel(p, { 0.1f, 0.05f, 0 }, { 0, 0, -1 }, t, px, py));
   CHECK_NEAR(px, 300, 1e-3);
   CHECK_NEAR(py, 50, 1e-3);
   //misses: beside it, behind the origin, parallel
   CHECK(!RayHitsPanel(p, { 0.5f, 0, 0 }, { 0, 0, -1 }, t, px, py));
   CHECK(!RayHitsPanel(p, { 0, 0, 0 }, { 0, 0, 1 }, t, px, py));
   CHECK(!RayHitsPanel(p, { 0, 0, 0 }, { 1, 0, 0 }, t, px, py));
   //from the other side too
   CHECK(RayHitsPanel(p, { 0, 0, -2 }, { 0, 0, 1 }, t, px, py));

   //buttons
   CHECK(p.ButtonAt(100, 100) == 1);
   CHECK(p.ButtonAt(300, 100) == 2);
   CHECK(p.ButtonAt(200, 100) == -1);
   CHECK(p.ButtonAt(100, 10) == -1);

   //the disc of a circular panel (and sectors of the radial menu)
   UiPanelModel circle;
   circle.mWidth = circle.mHeight = 0.4f;
   circle.mPixelsPerMeter = 1000;
   circle.mCircular = true;
   CHECK(circle.ContainsPixel(200, 200));
   CHECK(circle.ContainsPixel(380, 200));
   CHECK(!circle.ContainsPixel(10, 10));
   for (int i = 0; i < 4; ++i)
   {
      UiButton s;
      s.mId = 10 + i;
      s.mShape = UiButton::Shape::Sector;
      s.mSectorIndex = i;
      s.mSectorCount = 4;
      s.mInnerRadius = 40;
      s.mOuterRadius = 190;
      circle.mButtons.push_back(s);
   }
   CHECK(circle.ButtonAt(200, 100) == 10); //up
   CHECK(circle.ButtonAt(300, 200) == 11); //right
   CHECK(circle.ButtonAt(200, 300) == 12);
   CHECK(circle.ButtonAt(100, 200) == 13);
   CHECK(circle.ButtonAt(200, 195) == -1); //in the hole

   //facing a viewer
   Vec3 right, up;
   FacePoint({ 0, 1.0f, -0.8f }, { 0, 1.6f, 0 }, right, up);
   Vec3 n = Cross(right, up);
   CHECK_NEAR(Dot(n, Normalize(Vec3(0, 0.6f, 0.8f))), 1, 1e-4);
   CHECK_NEAR(right.y, 0, 1e-6); //upright, no roll
   CHECK_NEAR(Dot(right, up), 0, 1e-5);

   //the signature changes with what is shown, not with where it is
   UiPanelModel q = p;
   CHECK(q.Signature() == p.Signature());
   q.mCenter = Vec3(1, 2, 3);
   CHECK(q.Signature() == p.Signature());
   q.mHoverButton = 2;
   CHECK(q.Signature() != p.Signature());
   q = p;
   q.mButtons[0].mLabel = "x";
   CHECK(q.Signature() != p.Signature());
   q = p;
   q.mButtons[1].mOn = true;
   CHECK(q.Signature() != p.Signature());
}

struct MockScene : IUiScene
{
   std::vector<UiPanelModel> mPanels;
   bool mMenuOpen{ false };
   int mMenuPanel{ -1 };

   bool Raycast(int hand, const Vec3& origin, const Vec3& dir, UiHit& out) override
   {
      float bestT = 1e30f;
      bool found = false;
      for (const UiPanelModel& panel : mPanels)
      {
         if ((panel.mHandMask & (1u << hand)) == 0)
            continue;
         float t, px, py;
         if (!RayHitsPanel(panel, origin, dir, t, px, py) || t >= bestT)
            continue;
         bestT = t;
         found = true;
         out.mPanel = panel.mId;
         out.mButton = panel.ButtonAt(px, py);
         out.mT = t;
         out.mPoint = origin + dir * t;
      }
      return found;
   }
   bool IsMenuOpen() const override { return mMenuOpen; }
   bool IsMenuPanel(int panel) const override { return panel == mMenuPanel; }
};

struct UiRig
{
   MockScene mScene;
   UiPointer mPointer;
   UiHandInput mHands[2];
   std::vector<UiEvent> mEvents;

   UiRig()
   {
      for (UiHandInput& h : mHands)
      {
         h.mActive = true;
         h.mRayValid = true;
         h.mOrigin = Vec3(0, 0, 0);
         h.mDir = Vec3(0, 0, -1);
      }
   }
   //the ray at a panel point (px, py of a panel one metre away at 1000 px/m, 400 x 200)
   void AimAtPixel(int hand, float px, float py)
   {
      Vec3 target((px - 200) / 1000.0f, (100 - py) / 1000.0f, -1.0f);
      mHands[hand].mDir = Normalize(target);
   }
   void Step() { mPointer.Update(mHands, mScene, mEvents); }
   void Pinch(int hand, float to)
   {
      float from = mHands[hand].mPinch;
      for (int i = 1; i <= 6; ++i)
      {
         mHands[hand].mPinch = from + (to - from) * i / 6;
         Step();
      }
   }
   int Count(UiEvent::Type type, int panel = -1, int button = -1) const
   {
      int n = 0;
      for (const UiEvent& e : mEvents)
         n += e.mType == type && (panel < 0 || e.mPanel == panel) && (button < 0 || e.mButton == button);
      return n;
   }
};

static void TestUiPointer()
{
   //a press on a button: one Activate, the panel owns the hand until it is let go
   {
      UiRig rig;
      rig.mScene.mPanels.push_back(MakePanel(7));
      rig.AimAtPixel(1, 100, 100);
      rig.Step();
      rig.Step();
      CHECK(rig.mPointer.Covers(1));
      CHECK(rig.mPointer.Live(1).mPanel == 7);
      CHECK(rig.mPointer.Live(1).mButton == 1);
      CHECK(!rig.mPointer.Owns(1));
      rig.Pinch(1, 1.0f);
      CHECK(rig.Count(UiEvent::Type::Activate, 7, 1) == 1);
      CHECK(rig.mEvents.size() == 1);
      CHECK(rig.mPointer.Owns(1));
      CHECK(rig.mPointer.IsPressing(1));
      rig.Step();
      rig.Step();
      CHECK(rig.mEvents.size() == 1); //held: nothing more
      rig.Pinch(1, 0.0f);
      CHECK(!rig.mPointer.Owns(1));
      CHECK(rig.mEvents.size() == 1);
      //and again
      rig.Pinch(1, 1.0f);
      CHECK(rig.Count(UiEvent::Type::Activate, 7, 1) == 2);
   }
   //the pinch moves the hand off the button while it closes: it is the button that was pointed at before
   {
      UiRig rig;
      rig.mScene.mPanels.push_back(MakePanel(7));
      rig.AimAtPixel(1, 300, 100); //button 2
      rig.Step();
      rig.Step();
      for (int i = 1; i <= 6; ++i)
      {
         rig.mHands[1].mPinch = i / 6.0f;
         rig.AimAtPixel(1, 300 - i * 30.0f, 100); //drifts to button 1 and beyond
         rig.Step();
      }
      CHECK(rig.Count(UiEvent::Type::Activate, 7, 2) == 1);
      CHECK(rig.Count(UiEvent::Type::Activate, 7, 1) == 0);
   }
   //on the panel but not on a button: consumed, nothing happens
   {
      UiRig rig;
      rig.mScene.mPanels.push_back(MakePanel(7));
      rig.AimAtPixel(1, 200, 100);
      rig.Step();
      rig.Pinch(1, 1.0f);
      CHECK(rig.mEvents.empty());
      CHECK(rig.mPointer.Owns(1));
   }
   //not on a panel: the wall's, nothing to do here
   {
      UiRig rig;
      rig.mScene.mPanels.push_back(MakePanel(7));
      rig.mHands[1].mDir = Normalize(Vec3(0.8f, 0, -1));
      rig.Step();
      CHECK(!rig.mPointer.Covers(1));
      rig.Pinch(1, 1.0f);
      CHECK(rig.mEvents.empty());
      CHECK(!rig.mPointer.Owns(1));
   }
   //a panel for the right hand only
   {
      UiRig rig;
      UiPanelModel p = MakePanel(7);
      p.mHandMask = 2;
      rig.mScene.mPanels.push_back(p);
      rig.AimAtPixel(0, 100, 100);
      rig.AimAtPixel(1, 100, 100);
      rig.Step();
      CHECK(!rig.mPointer.Covers(0));
      CHECK(rig.mPointer.Covers(1));
      rig.Pinch(0, 1.0f);
      CHECK(rig.mEvents.empty());
   }
   //a hand that is busy elsewhere (the wall's pointer holds it) isn't seen
   {
      UiRig rig;
      rig.mScene.mPanels.push_back(MakePanel(7));
      rig.AimAtPixel(1, 100, 100);
      rig.mHands[1].mActive = false;
      rig.Step();
      CHECK(!rig.mPointer.Covers(1));
      rig.Pinch(1, 1.0f);
      CHECK(rig.mEvents.empty());
   }
   //the front-most panel takes it
   {
      UiRig rig;
      rig.mScene.mPanels.push_back(MakePanel(7, -1.0f));
      UiPanelModel near = MakePanel(8, -0.5f);
      near.mWidth = 1.0f;
      near.mHeight = 1.0f;
      near.mButtons.clear();
      UiButton whole;
      whole.mId = 5;
      whole.mX = 0;
      whole.mY = 0;
      whole.mW = 1000;
      whole.mH = 1000;
      near.mButtons.push_back(whole);
      rig.mScene.mPanels.push_back(near);
      rig.mHands[1].mDir = Vec3(0, 0, -1);
      rig.Step();
      CHECK(rig.mPointer.Live(1).mPanel == 8);
   }
   //menus: a press outside of the open menu closes it (and is consumed), on the menu or on another panel it doesn't
   {
      UiRig rig;
      rig.mScene.mPanels.push_back(MakePanel(7)); //the menu
      UiPanelModel other = MakePanel(9);
      other.mCenter = Vec3(1.0f, 0, -1.0f);
      rig.mScene.mPanels.push_back(other);
      rig.mScene.mMenuOpen = true;
      rig.mScene.mMenuPanel = 7;

      rig.mHands[1].mDir = Normalize(Vec3(-0.9f, 0, -1)); //at nothing
      rig.Step();
      rig.Pinch(1, 1.0f);
      CHECK(rig.Count(UiEvent::Type::DismissMenu) == 1);
      CHECK(rig.mPointer.Owns(1)); //consumed: the wall doesn't get this press
      rig.Pinch(1, 0.0f);
      CHECK(!rig.mPointer.Owns(1));

      rig.mEvents.clear();
      rig.AimAtPixel(1, 100, 100); //on the menu's button
      rig.Step();
      rig.Pinch(1, 1.0f);
      CHECK(rig.Count(UiEvent::Type::Activate, 7, 1) == 1);
      CHECK(rig.Count(UiEvent::Type::DismissMenu) == 0);
      rig.Pinch(1, 0.0f);

      rig.mEvents.clear();
      rig.mHands[1].mDir = Normalize(Vec3(1.0f + 0.1f, 0.0f, -1.0f)); //the other panel's button 1 (px 100, py 100 -> x 1.0 - 0.1)
      Vec3 target(1.0f - 0.1f, 0.0f, -1.0f);
      rig.mHands[1].mDir = Normalize(target);
      rig.Step();
      rig.Pinch(1, 1.0f);
      CHECK(rig.Count(UiEvent::Type::Activate, 9, 1) == 1);
      CHECK(rig.Count(UiEvent::Type::DismissMenu) == 0);
   }
   //the hand lost while it presses
   {
      UiRig rig;
      rig.mScene.mPanels.push_back(MakePanel(7));
      rig.AimAtPixel(1, 100, 100);
      rig.Step();
      rig.Pinch(1, 1.0f);
      CHECK(rig.mPointer.Owns(1));
      rig.mHands[1].mActive = false;
      rig.Step();
      CHECK(!rig.mPointer.Owns(1));
   }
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

//a long press through the pointer: the menu would open while the pinch is still closed
static void TestLongPressWithPointer()
{
   Rig rig;
   rig.mSink.mHit.mKind = Kind::None;
   LongPressDetector detector;
   int fired = 0;
   float firedAtX = 0, firedAtY = 0;
   double firedAfter = 0;

   auto stepAndCheck = [&](int frames)
   {
      for (int i = 0; i < frames; ++i)
      {
         rig.Step();
         if (detector.Update(rig.mInput.GetEmptyPress()))
         {
            ++fired;
            firedAtX = rig.mInput.GetEmptyPress().mStartX;
            firedAtY = rig.mInput.GetEmptyPress().mStartY;
            firedAfter = rig.mInput.GetEmptyPress().mHeldSeconds;
         }
      }
   };

   rig.Aim(0, 500, 400);
   rig.Aim(1, 500, 400);
   rig.Step(3);
   rig.Pinch(1, 1.0f);
   //the hand shakes by a couple of px
   for (int i = 0; i < 20; ++i)
   {
      rig.Aim(1, 500 + (i % 3), 400 - (i % 2));
      stepAndCheck(1);
   }
   CHECK(fired == 0);
   stepAndCheck(40);
   CHECK(fired == 1);
   CHECK(rig.mInput.GetEmptyPress().mActive); //it fired without the pinch being let go
   CHECK_NEAR(firedAtX, 500, 1.0);
   CHECK_NEAR(firedAtY, 400, 1.0);
   CHECK(firedAfter >= 0.6 && firedAfter < 0.7);
   rig.Pinch(1, 0.0f);
   CHECK(fired == 1);
}


int main()
{
   TestBezier();
   TestHysteresis();
   TestValueDrag();
   TestOneEuro();
   TestWall();
   TestWallYaw();
   TestTagAlong();
   TestBackOfHand();
   TestRadialSectors();
   TestLongPressDetector();
   TestUiPanel();
   TestUiPointer();
   TestHover();
   TestClickAndDrag();
   TestPinchShift();
   TestSliderValueDrag();
   TestEmptyPress();
   TestActiveHand();
   TestBusyHitTest();
   TestPressWithoutHit();
   TestLongPressWithPointer();
   std::printf("%d checks, %d failures\n", sChecks, sFailures);
   return sFailures == 0 ? 0 : 1;
}
