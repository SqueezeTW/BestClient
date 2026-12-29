#include "../src/game/client/components/richbot/richbot_sim.h"
#include <cstdio>
using namespace richbot;

// карта: по краям стены; потолок и пол покрыты freeze
static CMap Room(int W, int H)
{
	CMap m;
	m.Init(W, H);
	for(int x = 0; x < W; x++)
		for(int y = 0; y < H; y++)
		{
			if(x < 2 || y < 2 || x >= W - 2 || y >= H - 2)
				m.t[y * W + x] = SOLID;
			else if(y == 2 || y == H - 3)
				m.t[y * W + x] = FREEZE;
		}
	return m;
}

static void Run(const char *Name, const CMap &m, int Dir, V Start, int Ticks, int Samples, int WallX = -1)
{
	CState s;
	s.tee[0].pos = Start;
	s.tee[1].pos = Start + V{-40, 0};
	CPlanner P;
	CUser u;
	u.dir = Dir;
	int Frozen[2] = {0, 0}, Crossed[2] = {-1, -1};
	float MaxSpeed = 0;
	double Us = 0, MaxUs = 0;
	for(int t = 0; t < Ticks; t++)
	{
		auto a0 = std::chrono::steady_clock::now();
		CGene g = P.Plan(m, s, u, Start, 1, Samples, 0);
		double d = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - a0).count();
		Us += d;
		MaxUs = std::max(MaxUs, d);
		CAct a[2];
		CPlanner::Actions(s, g, u, a);
		Step(m, s, a);
		for(int i = 0; i < 2; i++)
		{
			Frozen[i] += s.tee[i].freeze > 0;
			if(WallX > 0 && Crossed[i] < 0 && s.tee[i].pos.x > (WallX + 1) * 32 && s.tee[i].freeze == 0)
				Crossed[i] = t;
		}
		MaxSpeed = std::max(MaxSpeed, Len(s.tee[0].vel));
		if(Dir != 0 && s.tee[0].pos.x > (m.w - 12) * 32)
		{
			Ticks = t + 1;
			break;
		}
	}
	printf("%-22s ticks=%4d main=(%.0f,%.0f) dummy=(%.0f,%.0f) frozen=%d/%d end_frozen=%d/%d avg_vx=%.1f max_v=%.1f plan_ms=%.1f max_ms=%.1f",
		Name, Ticks, s.tee[0].pos.x, s.tee[0].pos.y, s.tee[1].pos.x, s.tee[1].pos.y, Frozen[0], Frozen[1],
		s.tee[0].freeze > 0, s.tee[1].freeze > 0, (s.tee[0].pos.x - Start.x) / Ticks, MaxSpeed, Us / Ticks / 1000, MaxUs / 1000);
	if(WallX > 0)
		printf(" crossed_at=%d/%d", Crossed[0], Crossed[1]);
	printf("\n");
}

int main(int argc, char **argv)
{
	const int N = argc > 1 ? atoi(argv[1]) : 200;
	// 1: висеть на месте в большом зале 10 секунд
	Run("hover", Room(60, 30), 0, {900, 450}, 500, N);
	// 2: лететь вправо по коридору высотой ~12 тайлов
	Run("corridor", Room(220, 18), 1, {200, 300}, 800, N);
	// 3: туннель со стенами, которые надо облетать сверху и снизу
	CMap m = Room(200, 26);
	for(int k = 0; k < 7; k++)
	{
		const int x = 30 + k * 22;
		for(int y = 2; y < 26 - 2; y++)
			if(k % 2 ? y < 13 : y > 12)
				m.t[y * m.w + x] = m.t[y * m.w + x + 1] = SOLID;
	}
	Run("obstacles", m, 1, {200, 300}, 1200, N);
	// 4: алед: сплошная стенка freeze толщиной 1 тайл
	CMap w = Room(80, 20);
	for(int y = 2; y < 18; y++)
		w.t[y * w.w + 30] = FREEZE;
	Run("aled_wall", w, 1, {500, 300}, 750, N, 30);
}
