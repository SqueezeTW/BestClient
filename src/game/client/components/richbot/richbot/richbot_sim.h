// RichBot: физика двух тии (порт CCharacterCore с дефолтным тюнингом) + планировщик.
// Только стандартная библиотека, поэтому проверяется отдельно от клиента.
#ifndef GAME_CLIENT_COMPONENTS_RICHBOT_RICHBOT_SIM_H
#define GAME_CLIENT_COMPONENTS_RICHBOT_RICHBOT_SIM_H

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <queue>
#include <random>
#include <vector>

namespace richbot
{
struct V
{
	float x = 0, y = 0;
	V operator+(V o) const { return {x + o.x, y + o.y}; }
	V operator-(V o) const { return {x - o.x, y - o.y}; }
	V operator*(float s) const { return {x * s, y * s}; }
};
inline float Len(V a) { return std::sqrt(a.x * a.x + a.y * a.y); }
inline float Dot(V a, V b) { return a.x * b.x + a.y * b.y; }
inline V Norm(V a)
{
	float l = Len(a);
	return l > 1e-6f ? a * (1.0f / l) : V{0, 0};
}

enum ETile : uint8_t
{
	AIR,
	SOLID,
	NOHOOK,
	FREEZE,
	UNFREEZE,
	DEATH
};

struct CMap
{
	int w = 0, h = 0;
	std::vector<uint8_t> t;
	std::vector<int> goals; // тайлы финиша
	void Init(int W, int H)
	{
		goals.clear();
		w = W;
		h = H;
		t.assign((size_t)W * H, AIR);
	}
	int Tile(int tx, int ty) const
	{
		tx = std::clamp(tx, 0, w - 1);
		ty = std::clamp(ty, 0, h - 1);
		return t[(size_t)ty * w + tx];
	}
	int At(float x, float y) const { return Tile((int)std::lround(x) / 32, (int)std::lround(y) / 32); }
	bool Solid(float x, float y) const
	{
		int v = At(x, y);
		return v == SOLID || v == NOHOOK;
	}
	bool Box(V p) const { return Solid(p.x - 14, p.y - 14) || Solid(p.x + 14, p.y - 14) || Solid(p.x - 14, p.y + 14) || Solid(p.x + 14, p.y + 14); }
};

enum
{
	HOOK_RETRACTED = -1,
	HOOK_IDLE = 0,
	HOOK_FLYING = 4,
	HOOK_GRABBED = 5
};

struct CTee
{
	V pos, vel, hookPos, hookDir;
	int hookState = HOOK_IDLE;
	int hookedPlayer = -1;
	int hookTick = 0;
	int jumped = 0;
	int freeze = 0; // тиков заморозки
	int reload = 0;
	bool dead = false;
};

struct CAct
{
	int8_t dir = 0;
	bool jump = false;
	bool hook = false;
	bool fire = false;
	V aim{0, -1};
};

struct CState
{
	CTee tee[2];
};

inline float SaturatedAdd(float Min, float Max, float Cur, float Mod)
{
	if(Mod < 0)
	{
		if(Cur < Min)
			return Cur;
		return std::max(Cur + Mod, Min);
	}
	if(Cur > Max)
		return Cur;
	return std::min(Cur + Mod, Max);
}

inline void Release(CTee &c, int State)
{
	c.hookState = State;
	c.hookedPlayer = -1;
	c.hookPos = c.pos;
}

inline void CoreTick(const CMap &m, CState &s, int i, const CAct &in)
{
	CTee &c = s.tee[i];
	CTee &o = s.tee[i ^ 1];
	const bool Grounded = m.Solid(c.pos.x + 14, c.pos.y + 19) || m.Solid(c.pos.x - 14, c.pos.y + 19);
	const V Target = Norm(in.aim);
	c.vel.y += 0.5f;
	const float MaxSpeed = Grounded ? 10.0f : 5.0f;
	const float Accel = Grounded ? 2.0f : 1.5f;
	const float Friction = Grounded ? 0.5f : 0.95f;

	if(in.jump)
	{
		if(!(c.jumped & 1))
		{
			if(Grounded)
			{
				c.vel.y = -13.2f;
				c.jumped |= 1;
			}
			else if(!(c.jumped & 2))
			{
				c.vel.y = -12.0f;
				c.jumped |= 3;
			}
		}
	}
	else
		c.jumped &= ~1;

	if(in.hook)
	{
		if(c.hookState == HOOK_IDLE)
		{
			c.hookState = HOOK_FLYING;
			c.hookPos = c.pos + Target * 42.0f;
			c.hookDir = Target;
			c.hookedPlayer = -1;
			c.hookTick = 0;
		}
	}
	else
		Release(c, HOOK_IDLE);

	if(Grounded)
		c.jumped &= ~2;

	if(in.dir < 0)
		c.vel.x = SaturatedAdd(-MaxSpeed, MaxSpeed, c.vel.x, -Accel);
	else if(in.dir > 0)
		c.vel.x = SaturatedAdd(-MaxSpeed, MaxSpeed, c.vel.x, Accel);
	else
		c.vel.x *= Friction;

	if(c.hookState == HOOK_IDLE)
		c.hookPos = c.pos;
	else if(c.hookState >= 1 && c.hookState < 3)
		c.hookState++;
	else if(c.hookState == 3)
		c.hookState = HOOK_RETRACTED;
	else if(c.hookState == HOOK_FLYING)
	{
		V NewPos = c.hookPos + c.hookDir * 80.0f;
		if(Len(NewPos - c.pos) > 380.0f)
		{
			c.hookState = 1;
			NewPos = c.pos + Norm(NewPos - c.pos) * 380.0f;
		}
		int Hit = AIR;
		const V From = c.hookPos, D = NewPos - From;
		const int Steps = (int)(Len(D) / 4.0f) + 1;
		for(int k = 0; k <= Steps; k++)
		{
			V p = From + D * (k / (float)Steps);
			if(m.Solid(p.x, p.y))
			{
				Hit = m.At(p.x, p.y);
				NewPos = p;
				break;
			}
		}
		const V Seg = NewPos - From;
		const float L2 = Dot(Seg, Seg);
		const float u = L2 > 0 ? std::clamp(Dot(o.pos - From, Seg) / L2, 0.0f, 1.0f) : 0.0f;
		if(!o.dead && Len(o.pos - (From + Seg * u)) < 30.0f)
		{
			c.hookState = HOOK_GRABBED;
			c.hookedPlayer = i ^ 1;
		}
		if(c.hookState == HOOK_FLYING)
		{
			if(Hit == SOLID)
				c.hookState = HOOK_GRABBED;
			else if(Hit == NOHOOK)
				c.hookState = 1;
		}
		c.hookPos = NewPos;
	}

	if(c.hookState == HOOK_GRABBED)
	{
		if(c.hookedPlayer != -1)
			c.hookPos = o.pos;
		else if(Len(c.hookPos - c.pos) > 46.0f)
		{
			V Hv = Norm(c.hookPos - c.pos) * 3.0f;
			if(Hv.y > 0)
				Hv.y *= 0.3f;
			Hv.x *= ((Hv.x < 0 && in.dir < 0) || (Hv.x > 0 && in.dir > 0)) ? 0.95f : 0.75f;
			const V Nv = c.vel + Hv;
			if(Len(Nv) < 15.0f || Len(Nv) < Len(c.vel))
				c.vel = Nv;
		}
		c.hookTick++;
		if(c.hookedPlayer != -1 && c.hookTick > 60)
			Release(c, HOOK_RETRACTED);
	}
}

inline void Deferred(CState &s, int i)
{
	CTee &c = s.tee[i];
	CTee &o = s.tee[i ^ 1];
	if(o.dead)
		return;
	const float Dist = Len(c.pos - o.pos);
	if(Dist > 0)
	{
		const V Dir = Norm(c.pos - o.pos);
		if(Dist < 35.0f)
		{
			const float a = 28.0f * 1.45f - Dist;
			float Vel = 0.5f;
			if(Len(c.vel) > 0.0001f)
				Vel = 1 - (Dot(Norm(c.vel), Dir) + 1) / 2;
			c.vel = (c.vel + Dir * (a * Vel * 0.75f)) * 0.85f;
		}
		if(c.hookedPlayer == (i ^ 1) && Dist > 42.0f)
		{
			const float Drag = 3.0f * (Dist / 380.0f);
			o.vel.x = SaturatedAdd(-15, 15, o.vel.x, Drag * Dir.x * 1.5f);
			o.vel.y = SaturatedAdd(-15, 15, o.vel.y, Drag * Dir.y * 1.5f);
			c.vel.x = SaturatedAdd(-15, 15, c.vel.x, -Drag * Dir.x * 0.25f);
			c.vel.y = SaturatedAdd(-15, 15, c.vel.y, -Drag * Dir.y * 0.25f);
		}
	}
}

inline void Move(const CMap &m, CState &s, int i)
{
	CTee &c = s.tee[i];
	const CTee &o = s.tee[i ^ 1];
	const float Speed = Len(c.vel) * 50.0f;
	const float Ramp = Speed < 550.0f ? 1.0f : 1.0f / std::pow(1.4f, (Speed - 550.0f) / 2000.0f);
	c.vel.x *= Ramp;
	V p = c.pos;
	const int Max = (int)Len(c.vel);
	const float Fraction = 1.0f / (Max + 1);
	for(int k = 0; k <= Max; k++)
	{
		V n = p + c.vel * Fraction;
		if(m.Box(n))
		{
			int Hits = 0;
			if(m.Box({p.x, n.y}))
			{
				n.y = p.y;
				c.jumped &= c.vel.y > 0 ? ~2 : ~0;
				c.vel.y = 0;
				Hits++;
			}
			if(m.Box({n.x, p.y}))
			{
				n.x = p.x;
				c.vel.x = 0;
				Hits++;
			}
			if(Hits == 0)
			{
				n = p;
				c.vel = {0, 0};
			}
		}
		p = n;
	}
	c.vel.x *= 1.0f / Ramp;

	// тии не проходят друг сквозь друга
	const float Distance = Len(p - c.pos);
	if(!o.dead && Distance > 0 && Len(p - o.pos) < 28.0f + Distance)
	{
		V Last = c.pos;
		const V From = c.pos;
		for(int k = 0; k < (int)Distance + 1; k++)
		{
			const float a = k / Distance;
			const V q = From + (p - From) * a;
			const float D = Len(q - o.pos);
			if(D < 28.0f)
			{
				if(a > 0)
					c.pos = Last;
				else if(Len(p - o.pos) > D)
					c.pos = p;
				return;
			}
			Last = q;
		}
	}
	c.pos = p;
}

inline void Hammer(CState &s, int i, const CAct &in)
{
	CTee &c = s.tee[i];
	CTee &o = s.tee[i ^ 1];
	const V Start = c.pos + Norm(in.aim) * 21.0f;
	if(o.dead || Len(o.pos - Start) >= 42.0f)
		return; // клиент не отправляет удар, если он не попадёт
	const V Dir = Len(o.pos - c.pos) > 0 ? Norm(o.pos - c.pos) : V{0, -1};
	o.vel = o.vel + V{0, -1} + Norm(Dir + V{0, -1.1f}) * 10.0f;
	o.freeze = 0;
	c.reload = 16;
}

inline void CheckTiles(const CMap &m, CTee &c, V Prev)
{
	const V D = c.pos - Prev;
	const int Steps = (int)(Len(D) / 8.0f) + 1;
	for(int k = 1; k <= Steps; k++)
	{
		const V p = Prev + D * (k / (float)Steps);
		const int t = m.At(p.x, p.y);
		if(t == FREEZE)
			c.freeze = 150;
		else if(t == UNFREEZE)
			c.freeze = 0;
	}
	const float r = 28.0f / 3.0f;
	if(m.At(c.pos.x + r, c.pos.y - r) == DEATH || m.At(c.pos.x + r, c.pos.y + r) == DEATH ||
		m.At(c.pos.x - r, c.pos.y - r) == DEATH || m.At(c.pos.x - r, c.pos.y + r) == DEATH)
		c.dead = true;
}

inline void Step(const CMap &m, CState &s, const CAct aIn[2])
{
	CAct a[2] = {aIn[0], aIn[1]};
	for(int i = 0; i < 2; i++)
	{
		CTee &c = s.tee[i];
		if(c.reload > 0)
			c.reload--;
		if(c.freeze > 0 || c.dead)
		{
			c.freeze = std::max(0, c.freeze - 1);
			a[i].dir = 0;
			a[i].jump = a[i].hook = a[i].fire = false;
		}
	}
	for(int i = 0; i < 2; i++)
		if(a[i].fire && s.tee[i].reload == 0 && !s.tee[i].dead)
			Hammer(s, i, a[i]);
	for(int i = 0; i < 2; i++)
		if(!s.tee[i].dead)
			CoreTick(m, s, i, a[i]);
	for(int i = 0; i < 2; i++)
		if(!s.tee[i].dead)
			Deferred(s, i);
	for(int i = 0; i < 2; i++)
	{
		CTee &c = s.tee[i];
		if(c.dead)
			continue;
		const V Prev = c.pos;
		Move(m, s, i);
		// квантование, как в сети
		c.pos = {std::round(c.pos.x), std::round(c.pos.y)};
		c.vel = {std::round(c.vel.x * 256) / 256, std::round(c.vel.y * 256) / 256};
		CheckTiles(m, c, Prev);
	}
}

// ---------------- планировщик ----------------

struct CUser
{
	int dir = 0; // A/D
	int vert = 0; // -1 вверх, +1 вниз
	bool hook = false; // мейн цепляется туда, куда смотрит курсор
	V aim{0, -1};
};

// расстояние (в тайлах) от каждой клетки карты до цели
struct CPath
{
	int w = 0, h = 0;
	std::vector<float> d;
	static constexpr float NONE = 1e9f;

	float At(int x, int y) const { return x < 0 || y < 0 || x >= w || y >= h ? NONE : d[(size_t)y * w + x]; }

	void Build(const CMap &m, const std::vector<int> &Goals)
	{
		w = m.w;
		h = m.h;
		d.assign((size_t)w * h, NONE);
		using P = std::pair<float, int>;
		std::priority_queue<P, std::vector<P>, std::greater<P>> q;
		for(int id : Goals)
			if(id >= 0 && id < w * h && m.t[id] != SOLID && m.t[id] != NOHOOK && m.t[id] != DEATH)
			{
				d[id] = 0;
				q.push({0.0f, id});
			}
		const int ax[4] = {1, -1, 0, 0}, ay[4] = {0, 0, 1, -1};
		while(!q.empty())
		{
			const auto [Dist, id] = q.top();
			q.pop();
			if(Dist > d[id])
				continue;
			const int x = id % w, y = id / w;
			for(int k = 0; k < 4; k++)
			{
				const int nx = x + ax[k], ny = y + ay[k];
				if(nx < 0 || ny < 0 || nx >= w || ny >= h)
					continue;
				const int t = m.Tile(nx, ny);
				if(t == SOLID || t == NOHOOK || t == DEATH)
					continue;
				float Cost = 1.0f;
				if(t == FREEZE)
				{
					// стенка в 1 тайл по ходу движения берётся аледом, толстый freeze крайне дорог
					const bool Thin = m.Tile(nx + ax[k], ny + ay[k]) != FREEZE && m.Tile(nx - ax[k], ny - ay[k]) != FREEZE;
					Cost = Thin ? 10.0f : 40.0f;
				}
				else
					for(int j = 0; j < 4; j++)
					{
						const int n = m.Tile(nx + ax[j], ny + ay[j]);
						if(n == FREEZE || n == DEATH)
							Cost += 0.4f;
					}
				if(Dist + Cost < d[(size_t)ny * w + nx])
				{
					d[(size_t)ny * w + nx] = Dist + Cost;
					q.push({Dist + Cost, ny * w + nx});
				}
			}
		}
	}
};

constexpr int HORIZON = 36;
constexpr int MAXH = 60; // горизонт при аледе

struct CGene
{
	int8_t dir[2] = {0, 0};
	bool jump[2] = {false, false};
	bool hook[2] = {false, false};
	bool fire[2] = {false, true};
};
using CPlan = std::array<CGene, MAXH>;

class CPlanner
{
	std::mt19937 m_Rng;
	CPlan m_Best{};
	// поле расстояний (в тайлах) до края окна по направлению полёта
	static constexpr int FW = 61, FH = 41;
	std::array<float, FW * FH> m_Field{};
	int m_FieldX = 0, m_FieldY = 0;
	const CPath *m_pPath = nullptr;
	float m_Base = 0;
	int m_H = HORIZON;
	bool m_Aled = false;

	// значение поля в клетке карты
	float Cell(int tx, int ty) const
	{
		if(m_pPath)
			return m_pPath->At(tx, ty);
		const int x = tx - m_FieldX, y = ty - m_FieldY;
		return x < 0 || y < 0 || x >= FW || y >= FH || m_Field[y * FW + x] >= 1e5f ? CPath::NONE : m_Field[y * FW + x];
	}

	// идём вниз по полю: куда ведёт путь и есть ли на нём freeze
	bool Walk(const CMap &m, V From, int Steps, int &EndX, int &EndY) const
	{
		int x = (int)From.x / 32, y = (int)From.y / 32;
		bool Freeze = false;
		for(int n = 0; n < Steps; n++)
		{
			int bx = x, by = y;
			float Best = Cell(x, y);
			const int ax[4] = {1, -1, 0, 0}, ay[4] = {0, 0, 1, -1};
			for(int k = 0; k < 4; k++)
				if(Cell(x + ax[k], y + ay[k]) < Best)
				{
					Best = Cell(x + ax[k], y + ay[k]);
					bx = x + ax[k];
					by = y + ay[k];
				}
			if(bx == x && by == y)
				break;
			x = bx;
			y = by;
			Freeze |= m.Tile(x, y) == FREEZE;
		}
		EndX = x;
		EndY = y;
		return Freeze;
	}

	int Rand(int n) { return (int)(m_Rng() % n); }
	bool Chance(int Percent) { return Rand(100) < Percent; }

	void Mutate(CPlan &p, const CUser &u)
	{
		const int Count = 1 + Rand(4);
		for(int n = 0; n < Count; n++)
		{
			const int From = Chance(35) ? 0 : Rand(m_H);
			const int To = std::min(m_H, From + 2 + Rand(18));
			const int i = Rand(2);
			const int What = Rand(4);
			const int Dir = (u.dir != 0 && Chance(50)) ? u.dir : Rand(3) - 1;
			const bool On = Chance(What == 3 ? 75 : 45);
			for(int t = From; t < To; t++)
			{
				if(What == 0)
					p[t].dir[i] = Dir;
				else if(What == 1)
					p[t].jump[i] = On;
				else if(What == 2)
					p[t].hook[i] = On;
				else
					p[t].fire[i] = On;
			}
		}
	}

	void BuildField(const CMap &m, V Center, const CUser &u)
	{
		const int cx = (int)Center.x / 32, cy = (int)Center.y / 32;
		m_FieldX = cx - FW / 2;
		m_FieldY = cy - FH / 2;
		m_Field.fill(1e6f);
		using P = std::pair<float, int>;
		std::priority_queue<P, std::vector<P>, std::greater<P>> q;
		auto Free = [&](int x, int y) {
			const int t = m.Tile(m_FieldX + x, m_FieldY + y);
			return t != SOLID && t != NOHOOK && t != DEATH;
		};
		auto Seed = [&](int x, int y, float c) {
			if(Free(x, y) && m.Tile(m_FieldX + x, m_FieldY + y) != FREEZE)
			{
				m_Field[y * FW + x] = c;
				q.push({c, y * FW + x});
			}
		};
		if(u.dir != 0)
		{
			// цель: столбец на 24 тайла впереди; выше/ниже нужной высоты чуть дороже
			const int x = u.dir > 0 ? FW / 2 + 24 : FW / 2 - 24;
			for(int y = 0; y < FH; y++)
				Seed(x, y, std::fabs((float)(y - (FH / 2 + u.vert * 8))) * 0.6f);
		}
		else
		{
			// если точка цели внутри стены или freeze, берём ближайшую свободную к центру
			int y = FH / 2 + u.vert * 8;
			while(y != FH / 2 && (!Free(FW / 2, y) || m.Tile(m_FieldX + FW / 2, m_FieldY + y) == FREEZE))
				y += y < FH / 2 ? 1 : -1;
			Seed(FW / 2, y, 0);
		}
		while(!q.empty())
		{
			const auto [d, id] = q.top();
			q.pop();
			if(d > m_Field[id])
				continue;
			const int x = id % FW, y = id / FW;
			const int ax[4] = {1, -1, 0, 0}, ay[4] = {0, 0, 1, -1};
			for(int k = 0; k < 4; k++)
			{
				const int nx = x + ax[k], ny = y + ay[k];
				if(nx < 0 || ny < 0 || nx >= FW || ny >= FH || !Free(nx, ny))
					continue;
				float Cost = 1.0f;
				if(m.Tile(m_FieldX + nx, m_FieldY + ny) == FREEZE)
					Cost = 5.0f; // сквозь тонкий freeze можно только аледом
				else
					for(int j = 0; j < 4; j++)
					{
						const int t = m.Tile(m_FieldX + nx + ax[j], m_FieldY + ny + ay[j]);
						if(t == FREEZE || t == DEATH)
							Cost += 0.4f; // держаться середины коридора
					}
				if(d + Cost < m_Field[ny * FW + nx])
				{
					m_Field[ny * FW + nx] = d + Cost;
					q.push({d + Cost, ny * FW + nx});
				}
			}
		}
	}

	float Field(V p) const
	{
		// билинейно, чтобы планировщик видел движение меньше тайла
		const float fx = p.x / 32 - 0.5f, fy = p.y / 32 - 0.5f;
		const int x = (int)std::floor(fx), y = (int)std::floor(fy);
		const float ax = fx - x, ay = fy - y;
		float Sum = 0, Weight = 0;
		for(int dy = 0; dy < 2; dy++)
			for(int dx = 0; dx < 2; dx++)
			{
				const float v = Cell(x + dx, y + dy);
				const float w = (dx ? ax : 1 - ax) * (dy ? ay : 1 - ay);
				if(v < CPath::NONE)
				{
					Sum += v * w;
					Weight += w;
				}
			}
		// вычитаем базу, чтобы стоимость не зависела от длины всей карты
		return Weight > 0.001f ? std::max(0.0f, Sum / Weight - m_Base) : 300.0f;
	}

public:
	explicit CPlanner(uint32_t Seed = 1234) : m_Rng(Seed) {}

	static void Actions(const CState &s, const CGene &g, const CUser &u, CAct a[2])
	{
		for(int i = 0; i < 2; i++)
		{
			a[i].dir = g.dir[i];
			a[i].jump = g.jump[i];
			a[i].hook = g.hook[i];
			a[i].fire = g.fire[i];
			a[i].aim = s.tee[i ^ 1].pos - s.tee[i].pos;
			if(std::fabs(a[i].aim.x) < 1 && std::fabs(a[i].aim.y) < 1)
				a[i].aim = {0, -1};
		}
		if(u.hook) // хук мейна задаёт игрок
		{
			a[0].hook = true;
			a[0].fire = false;
			a[0].aim = u.aim;
		}
	}

	float Score(const CMap &m, CState s, const CPlan &p, const CUser &u, float Abort) const
	{
		float Cost = 0, Gamma = 1;
		const float JumpCost = m_Aled ? 40.0f : 250.0f;
		for(int t = 0; t < m_H; t++)
		{
			CAct a[2];
			Actions(s, p[t], u, a);
			const int Had[2] = {s.tee[0].jumped & 2, s.tee[1].jumped & 2};
			Step(m, s, a);
			for(int i = 0; i < 2; i++)
				if(!Had[i] && (s.tee[i].jumped & 2))
					Cost += JumpCost; // даблджамп бережём
			for(int i = 0; i < 2; i++)
			{
				const CTee &c = s.tee[i];
				if(c.dead)
					Cost += 4000 * Gamma;
				if(c.freeze > 0)
					Cost += (m_Aled ? 4.0f : 20.0f) * Gamma;
				Cost += Field(c.pos) * (i == 0 || m_Aled ? 1.0f : 0.5f) * Gamma;
			}
			const float Apart = Len(s.tee[0].pos - s.tee[1].pos);
			Cost += std::max(0.0f, Apart - 80.0f) * 0.08f * Gamma;
			Gamma *= 0.97f;
			if(Cost > Abort)
				return Cost;
		}
		// что будет после горизонта
		for(int i = 0; i < 2; i++)
		{
			const CTee &c = s.tee[i];
			Cost += Field(c.pos) * 40;
			if((c.jumped & 2) && !m_Aled)
				Cost += 120;
			if(c.freeze > 0)
				Cost += 1500;
			if(u.dir == 0)
				Cost += Len(c.vel) * 3;
			V q = c.pos, v = c.vel;
			for(int k = 0; k < 16; k++)
			{
				v.y += 0.5f;
				q = q + v;
				const int Tile = m.At(q.x, q.y);
				if(Tile == FREEZE || Tile == DEATH)
				{
					Cost += (16 - k) * 6.0f;
					break;
				}
				if(m.Box(q))
					break;
			}
		}
		return Cost;
	}

	void Reset() { m_Best = CPlan{}; }
	bool Aled() const { return m_Aled; }

	// Elapsed: сколько тиков прошло с прошлого вызова
	CGene Plan(const CMap &m, const CState &s, const CUser &In, V Anchor, int Elapsed, int Samples, int BudgetUs, const CPath *pPath = nullptr)
	{
		CUser u = In;
		for(int e = 0; e < std::min(Elapsed, MAXH); e++)
			std::rotate(m_Best.begin(), m_Best.begin() + 1, m_Best.end()), m_Best[MAXH - 1] = m_Best[MAXH - 2];
		m_pPath = pPath;
		if(!m_pPath)
			BuildField(m, u.dir != 0 ? s.tee[0].pos : Anchor, u);
		// режим аледа: на пути любой из тии есть freeze или кто-то уже заморожен
		bool Aled = false;
		int ex = 0, ey = 0;
		for(int i = 0; i < 2; i++)
		{
			Aled |= s.tee[i].freeze > 0;
			Aled |= Walk(m, s.tee[i].pos, 8, ex, ey);
		}
		m_Aled = Aled;
		m_H = Aled ? MAXH : HORIZON;
		if(Aled && BudgetUs > 0)
			BudgetUs = BudgetUs * 3 / 2;
		m_Base = 0;
		if(m_pPath)
		{
			Walk(m, s.tee[0].pos, 6, ex, ey);
			const int Dx = ex - (int)s.tee[0].pos.x / 32, Dy = ey - (int)s.tee[0].pos.y / 32;
			u.dir = Dx > 1 ? 1 : Dx < -1 ? -1 : 0;
			u.vert = Dy > 2 ? 1 : Dy < -2 ? -1 : 0;
			const float Here = Cell((int)s.tee[0].pos.x / 32, (int)s.tee[0].pos.y / 32);
			m_Base = Here < CPath::NONE ? std::max(0.0f, Here - 60.0f) : 0.0f;
		}

		CPlan Best = m_Best;
		float BestCost = Score(m, s, Best, u, 1e18f);
		auto Try = [&](const CPlan &p) {
			const float c = Score(m, s, p, u, BestCost);
			if(c < BestCost)
			{
				BestCost = c;
				Best = p;
			}
		};
		// заготовки: обычный хаммерфлай и хаммерфлай с хуком
		for(int Variant = 0; Variant < 6; Variant++)
		{
			CPlan p{};
			for(auto &g : p)
			{
				g.dir[0] = g.dir[1] = u.dir;
				g.fire[0] = Variant >= 3;
				g.hook[0] = Variant % 3 == 1;
				g.hook[1] = Variant % 3 == 2;
			}
			Try(p);
		}
		// заготовки для аледа: прыжок в разный момент, хук с отпусканием, оба молотят
		if(u.dir != 0 || m_Aled)
			for(int JumpAt : {0, 6, 14, 24})
				for(int Hooker = 0; Hooker < 2; Hooker++)
					for(int ReleaseAt : {0, 10, 20, 30})
					{
						CPlan p{};
						for(int t = 0; t < m_H; t++)
						{
							p[t].dir[0] = p[t].dir[1] = u.dir;
							p[t].fire[0] = p[t].fire[1] = true;
							p[t].jump[0] = p[t].jump[1] = t >= JumpAt && t < JumpAt + 4;
							p[t].hook[Hooker] = t < ReleaseAt;
						}
						Try(p);
					}
		const auto Start = std::chrono::steady_clock::now();
		for(int n = 0; n < Samples; n++)
		{
			if(BudgetUs > 0 && (n & 15) == 15 && std::chrono::steady_clock::now() - Start > std::chrono::microseconds(BudgetUs))
				break;
			CPlan p = Best;
			Mutate(p, u);
			Try(p);
		}
		std::fill(Best.begin() + m_H, Best.end(), Best[m_H - 1]);
		m_Best = Best;
		return Best[0];
	}
};
} // namespace richbot

#endif
