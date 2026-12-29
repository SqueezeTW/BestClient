#include "../src/game/client/components/richbot/richbot_sim.h"
#include <cstdio>
#include <string>
using namespace richbot;

static CMap Box(int W, int H)
{
	CMap m;
	m.Init(W, H);
	for(int x = 0; x < W; x++)
		for(int y = 0; y < H; y++)
			if(x < 1 || y < 1 || x >= W - 1 || y >= H - 1)
				m.t[y * W + x] = SOLID;
	return m;
}
static void Fill(CMap &m, int x0, int y0, int x1, int y1, int Tile)
{
	for(int y = y0; y <= y1; y++)
		for(int x = x0; x <= x1; x++)
			m.t[y * m.w + x] = Tile;
}

static void Run(const char *Name, CMap &m, int Gx, int Gy, V Start)
{
	int Ok = 0, Frozen = 0, Jumps = 0;
	double Time = 0;
	for(int Seed = 1; Seed <= 4; Seed++)
	{
		CState s;
		s.tee[0].pos = Start;
		s.tee[1].pos = Start + V{-40, 0};
		CPath Path;
		Path.Build(m, {Gy * m.w + Gx});
		CPlanner P(Seed);
		CUser u;
		int t;
		for(t = 0; t < 2000; t++)
		{
			CGene g = P.Plan(m, s, u, Start, 1, 300, 5000, &Path);
			CAct a[2];
			CPlanner::Actions(s, g, u, a);
			const int j0 = s.tee[0].jumped & 2, j1 = s.tee[1].jumped & 2;
			Step(m, s, a);
			Jumps += (!j0 && (s.tee[0].jumped & 2)) + (!j1 && (s.tee[1].jumped & 2));
			Frozen += (s.tee[0].freeze > 0) + (s.tee[1].freeze > 0);
			if(Path.At((int)s.tee[0].pos.x / 32, (int)s.tee[0].pos.y / 32) < 2 && Path.At((int)s.tee[1].pos.x / 32, (int)s.tee[1].pos.y / 32) < 8 && !s.tee[0].freeze && !s.tee[1].freeze)
				break;
		}
		if(t < 2000)
		{
			Ok++;
			Time += t / 50.0;
		}
		else
			printf("  fail seed=%d main=(%d,%d f%d) dummy=(%d,%d f%d)\n", Seed, (int)s.tee[0].pos.x / 32, (int)s.tee[0].pos.y / 32, s.tee[0].freeze, (int)s.tee[1].pos.x / 32, (int)s.tee[1].pos.y / 32, s.tee[1].freeze);
	}
	printf("%-14s reached %d/4 avg_time=%.1fs frozen_ticks=%d air_jumps=%d\n", Name, Ok, Ok ? Time / Ok : 0, Frozen / 4, Jumps / 4);
	fflush(stdout);
}

int main(int argc, char **argv)
{
	const std::string Only = argc > 1 ? argv[1] : "";
	{ // змейка: вправо, вниз, влево, вниз, вправо; стены с freeze
		CMap m = Box(70, 34);
		Fill(m, 1, 11, 56, 12, SOLID);
		Fill(m, 13, 22, 68, 23, SOLID);
		Fill(m, 1, 10, 56, 10, FREEZE);
		Fill(m, 13, 21, 68, 21, FREEZE);
		if(Only.empty() || Only == "maze")
			Run("maze", m, 66, 29, {200, 200});
	}
	{ // стенка freeze 1 тайл в низком коридоре
		CMap m = Box(60, 9);
		Fill(m, 20, 1, 20, 7, FREEZE);
		if(Only.empty() || Only == "aled_wall")
			Run("aled_wall", m, 50, 6, {470, 240});
	}
	{ // алед вверх: горизонтальная freeze перегородка в шахте
		CMap m = Box(14, 40);
		Fill(m, 1, 22, 12, 22, FREEZE);
		if(Only.empty() || Only == "aled_up")
			Run("aled_up", m, 6, 4, {240, 38 * 32 + 17});
	}
	{ // алед вниз
		CMap m = Box(14, 40);
		Fill(m, 1, 18, 12, 18, FREEZE);
		if(Only.empty() || Only == "aled_down")
			Run("aled_down", m, 6, 37, {240, 5 * 32});
	}
}
