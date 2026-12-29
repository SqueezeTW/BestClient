#include "richbot.h"

#include <engine/client.h>
#include <engine/shared/config.h>
#include <game/client/gameclient.h>
#include <game/collision.h>
#include <game/mapitems.h>

#include <algorithm>
#include <cstdio>

using namespace richbot;

void CRichBot::OnConsoleInit()
{
	Console()->Register("richbot_toggle", "", CFGFLAG_CLIENT, ConToggle, this, "Переключить обычную игру / RichBot");
	Console()->Register("richbot_budget", "i[ms]", CFGFLAG_CLIENT, ConBudget, this, "Время на расчёт за тик, мс (1-15)");
	Console()->Register("richbot_auto", "", CFGFLAG_CLIENT, ConAuto, this, "Бот сам идёт к финишу или заданной цели");
	Console()->Register("richbot_goal", "", CFGFLAG_CLIENT, ConGoal, this, "Поставить цель: курсор или центр камеры в /spec");
	Console()->Register("richbot_goal_clear", "", CFGFLAG_CLIENT, ConGoalClear, this, "Вернуть целью финиш карты");
	Console()->Register("richbot_debug", "", CFGFLAG_CLIENT, ConDebug, this, "Показывать расхождение предсказания с игрой");
}

void CRichBot::Say(const char *pText)
{
	GameClient()->m_Chat.Echo(pText);
}

void CRichBot::ConAuto(IConsole::IResult *pResult, void *pUserData)
{
	CRichBot *pSelf = static_cast<CRichBot *>(pUserData);
	pSelf->m_Auto = !pSelf->m_Auto;
	pSelf->m_PathDirty = true;
	pSelf->Say(pSelf->m_Auto ? "RichBot: автопрохождение ВКЛ" : "RichBot: автопрохождение ВЫКЛ");
}

void CRichBot::ConGoal(IConsole::IResult *pResult, void *pUserData)
{
	CRichBot *pSelf = static_cast<CRichBot *>(pUserData);
	CGameClient *pGame = pSelf->GameClient();
	const int Id = pGame->m_aLocalIds[g_Config.m_ClDummy];
	if(Id < 0)
		return;
	vec2 Pos;
	if(pGame->m_Snap.m_SpecInfo.m_Active)
		Pos = pGame->m_Camera.m_Center;
	else
	{
		const vec2 Me = pGame->m_aClients[Id].m_Predicted.m_Pos;
		const vec2 Mouse = pGame->m_Controls.m_aMousePos[g_Config.m_ClDummy];
		Pos.x = Me.x + Mouse.x;
		Pos.y = Me.y + Mouse.y;
	}
	const int W = pSelf->Collision()->GetWidth();
	const int X = std::clamp((int)Pos.x / 32, 0, W - 1);
	const int Y = std::clamp((int)Pos.y / 32, 0, pSelf->Collision()->GetHeight() - 1);
	pSelf->m_Goal = Y * W + X;
	pSelf->m_PathDirty = true;
	pSelf->Say("RichBot: цель поставлена");
}

void CRichBot::ConGoalClear(IConsole::IResult *pResult, void *pUserData)
{
	CRichBot *pSelf = static_cast<CRichBot *>(pUserData);
	pSelf->m_Goal = -1;
	pSelf->m_PathDirty = true;
	pSelf->Say("RichBot: цель = финиш карты");
}

void CRichBot::ConDebug(IConsole::IResult *pResult, void *pUserData)
{
	CRichBot *pSelf = static_cast<CRichBot *>(pUserData);
	pSelf->m_Debug = !pSelf->m_Debug;
	pSelf->Say(pSelf->m_Debug ? "RichBot: отладка ВКЛ" : "RichBot: отладка ВЫКЛ");
}

void CRichBot::ConToggle(IConsole::IResult *pResult, void *pUserData)
{
	CRichBot *pSelf = static_cast<CRichBot *>(pUserData);
	pSelf->m_Enabled = !pSelf->m_Enabled;
	if(!pSelf->m_Enabled)
		pSelf->Stop();
	else if(!pSelf->Client()->DummyConnected())
		pSelf->GameClient()->m_Chat.Echo("RichBot: сначала подключите дамми");
	pSelf->GameClient()->m_Chat.Echo(pSelf->m_Enabled ? "RichBot: ВКЛ" : "RichBot: ВЫКЛ");
}

void CRichBot::ConBudget(IConsole::IResult *pResult, void *pUserData)
{
	static_cast<CRichBot *>(pUserData)->m_BudgetMs = std::clamp(pResult->GetInteger(0), 1, 15);
}

void CRichBot::OnReset()
{
	m_Driving = false;
	m_aRelease[0] = m_aRelease[1] = false;
	m_LastTick = -1;
	m_HasAnchor = false;
	m_HasPredicted = false;
	m_Planner.Reset();
}

void CRichBot::OnMapLoad()
{
	m_MapDirty = true;
	m_PathDirty = true;
	m_Goal = -1;
}

bool CRichBot::CanRun() const
{
	if(!m_Enabled || Client()->State() != IClient::STATE_ONLINE || !Client()->DummyConnected())
		return false;
	if(GameClient()->m_Chat.IsActive() || GameClient()->m_Menus.IsActive() || GameClient()->m_Snap.m_SpecInfo.m_Active)
		return false;
	for(int i = 0; i < 2; i++)
	{
		const int Id = GameClient()->m_aLocalIds[i];
		if(Id < 0 || !GameClient()->m_Snap.m_aCharacters[Id].m_Active)
			return false;
	}
	return true;
}

void CRichBot::Stop()
{
	if(!m_Driving)
		return;
	m_Driving = false;
	m_HasAnchor = false;
	m_HasPredicted = false;
	m_LastTick = -1;
	m_Planner.Reset();
	// отпускаем всё на сервере: иначе дамми продолжит держать хук/кнопку
	m_aRelease[0] = m_aRelease[1] = true;
	for(int i = 0; i < 2; i++)
		m_aFire[i] = (m_aFire[i] + 1) & ~1;
	GameClient()->m_Controls.m_aInputData[g_Config.m_ClDummy].m_Fire = m_aFire[0];
	GameClient()->m_DummyInput.m_Fire = m_aFire[1];
	GameClient()->m_DummyInput.m_Direction = 0;
	GameClient()->m_DummyInput.m_Jump = 0;
	GameClient()->m_DummyInput.m_Hook = 0;
}

void CRichBot::BuildMap()
{
	const int W = Collision()->GetWidth();
	const int H = Collision()->GetHeight();
	m_Map.Init(W, H);
	for(int i = 0; i < W * H; i++)
	{
		const int Game = Collision()->GetTileIndex(i);
		const int Front = Collision()->GetFrontTileIndex(i);
		auto Is = [&](int Tile) { return Game == Tile || Front == Tile; };
		uint8_t Out = AIR;
		if(Game == TILE_SOLID)
			Out = SOLID;
		else if(Game == TILE_NOHOOK)
			Out = NOHOOK;
		else if(Is(TILE_DEATH))
			Out = DEATH;
		else if(Is(TILE_FREEZE) || Is(TILE_DFREEZE))
			Out = FREEZE;
		else if(Is(TILE_UNFREEZE))
			Out = UNFREEZE;
		m_Map.t[i] = Out;
		if(Is(TILE_FINISH))
			m_Map.goals.push_back(i);
	}
	m_MapDirty = false;
}

void CRichBot::Think()
{
	const int Dummy = g_Config.m_ClDummy;
	const int Tick = Client()->PredGameTick(Dummy);
	if(Tick == m_LastTick)
		return;
	const int Elapsed = m_LastTick < 0 ? 0 : std::clamp(Tick - m_LastTick, 0, HORIZON);
	m_LastTick = Tick;

	if(m_MapDirty)
		BuildMap();

	const CControls &Controls = GameClient()->m_Controls;
	if(!m_Driving)
	{
		m_Driving = true;
		m_aReload[0] = m_aReload[1] = 0;
		m_aFire[0] = Controls.m_aInputData[Dummy].m_Fire;
		m_aFire[1] = GameClient()->m_DummyInput.m_Fire;
	}

	// состояние обеих тии из предсказания клиента; 0 = та, которой управляет игрок
	CState State;
	const int aId[2] = {GameClient()->m_aLocalIds[Dummy], GameClient()->m_aLocalIds[!Dummy]};
	for(int i = 0; i < 2; i++)
	{
		const CCharacterCore &Core = GameClient()->m_aClients[aId[i]].m_Predicted;
		CTee &Tee = State.tee[i];
		Tee.pos = {Core.m_Pos.x, Core.m_Pos.y};
		Tee.vel = {Core.m_Vel.x, Core.m_Vel.y};
		Tee.hookPos = {Core.m_HookPos.x, Core.m_HookPos.y};
		Tee.hookDir = {Core.m_HookDir.x, Core.m_HookDir.y};
		Tee.hookState = Core.m_HookState;
		Tee.hookTick = Core.m_HookTick;
		Tee.jumped = Core.m_Jumped;
		Tee.freeze = Core.m_DeepFrozen ? 150 : std::max(0, Core.m_FreezeEnd - Tick);
		m_aReload[i] = std::max(0, m_aReload[i] - Elapsed);
		Tee.reload = m_aReload[i];
	}
	for(int i = 0; i < 2; i++)
		if(State.tee[i].hookState == richbot::HOOK_GRABBED && Len(State.tee[i].hookPos - State.tee[i ^ 1].pos) < 30.0f)
			State.tee[i].hookedPlayer = i ^ 1;

	// намерения игрока: A/D = направление, прыжок или курсор = вверх/вниз, хук = хук мейна
	CUser User;
	User.dir = (Controls.m_aInputDirectionRight[Dummy] ? 1 : 0) - (Controls.m_aInputDirectionLeft[Dummy] ? 1 : 0);
	User.hook = Controls.m_aInputData[Dummy].m_Hook != 0;
	User.aim = {Controls.m_aMousePos[Dummy].x, Controls.m_aMousePos[Dummy].y};
	if(Controls.m_aInputData[Dummy].m_Jump)
		User.vert = -1;
	else if(User.dir != 0 && !User.hook && std::fabs(Norm(User.aim).y) > 0.5f)
		User.vert = User.aim.y < 0 ? -1 : 1;

	// расхождение предсказания прошлого тика с игрой
	if(m_Debug && m_HasPredicted && Elapsed == 1)
	{
		for(int i = 0; i < 2; i++)
		{
			const float Err = Len(State.tee[i].pos - m_Predicted.tee[i].pos);
			m_ErrSum += Err;
			m_ErrMax = std::max(m_ErrMax, Err);
			m_ErrCount++;
		}
		if(m_ErrCount >= 200)
		{
			char aBuf[128];
			std::snprintf(aBuf, sizeof(aBuf), "RichBot: ошибка предсказания ср=%.2f макс=%.1f, алед=%d", m_ErrSum / m_ErrCount, m_ErrMax, (int)m_Planner.Aled());
			Say(aBuf);
			m_ErrSum = m_ErrMax = 0;
			m_ErrCount = 0;
		}
	}

	// автопрохождение: пока игрок не жмёт A/D или прыжок
	const CPath *pPath = nullptr;
	if(m_Auto)
	{
		if(m_PathDirty)
		{
			if(m_Goal >= 0)
				m_Path.Build(m_Map, {m_Goal});
			else
				m_Path.Build(m_Map, m_Map.goals);
			m_PathDirty = false;
			m_BestDist = 1e9f;
			m_StuckTicks = 0;
		}
		const float Dist = m_Path.At((int)State.tee[0].pos.x / 32, (int)State.tee[0].pos.y / 32);
		if(Dist >= CPath::NONE)
		{
			Say("RichBot: путь к цели не найден (нет финиша, нужен телепорт или цель в стене)");
			m_Auto = false;
		}
		else if(Dist < 1.5f)
		{
			Say("RichBot: цель достигнута");
			m_Auto = false;
		}
		else if(User.dir == 0 && User.vert == 0)
		{
			pPath = &m_Path;
			if(Dist < m_BestDist - 1)
			{
				m_BestDist = Dist;
				m_StuckTicks = 0;
			}
			else if((m_StuckTicks += Elapsed) > 500)
			{
				Say("RichBot: застрял, пробую другие варианты");
				m_Planner.Reset();
				m_StuckTicks = 0;
			}
		}
	}

	if(User.dir != 0 || User.vert != 0 || !m_HasAnchor || m_Auto)
	{
		m_Anchor = State.tee[0].pos;
		m_HasAnchor = true;
	}

	const CGene Gene = m_Planner.Plan(m_Map, State, User, m_Anchor, Elapsed, 300, m_BudgetMs * 1000, pPath);
	CAct aAct[2];
	CPlanner::Actions(State, Gene, User, aAct);
	m_Predicted = State;
	Step(m_Map, m_Predicted, aAct);
	m_HasPredicted = true;

	for(int i = 0; i < 2; i++)
	{
		const CTee &Tee = State.tee[i];
		const bool WouldHit = Len(State.tee[i ^ 1].pos - (Tee.pos + Norm(aAct[i].aim) * 21.0f)) < 42.0f;
		const bool Fire = aAct[i].fire && Tee.freeze == 0 && m_aReload[i] == 0 && WouldHit;
		if(Fire)
		{
			m_aFire[i] = (m_aFire[i] + 1) | 1; // новое нажатие
			m_aReload[i] = State.tee[i ^ 1].freeze > 0 ? 7 : 16;
		}
		else
			m_aFire[i] = (m_aFire[i] + 1) & ~1;
		m_aOutDir[i] = aAct[i].dir;
		m_aOutJump[i] = aAct[i].jump;
		m_aOutHook[i] = aAct[i].hook;
		m_aOutX[i] = (int)aAct[i].aim.x;
		m_aOutY[i] = (int)aAct[i].aim.y;
		if(m_aOutX[i] == 0 && m_aOutY[i] == 0)
			m_aOutY[i] = -1;
	}
}

bool CRichBot::OnSnapInput(int *pData, bool Dummy, int *pSize)
{
	const int i = Dummy ? 1 : 0;
	CNetObj_PlayerInput Input = {};
	Input.m_PlayerFlags = PLAYERFLAG_PLAYING;
	Input.m_WantedWeapon = WEAPON_HAMMER + 1;

	if(CanRun())
	{
		Think();
		Input.m_Direction = m_aOutDir[i];
		Input.m_Jump = m_aOutJump[i];
		Input.m_Hook = m_aOutHook[i];
		Input.m_TargetX = m_aOutX[i];
		Input.m_TargetY = m_aOutY[i];
	}
	else
	{
		Stop();
		if(!m_aRelease[i])
			return false;
		m_aRelease[i] = false;
		Input.m_TargetY = -1;
	}
	Input.m_Fire = m_aFire[i];
	mem_copy(pData, &Input, sizeof(Input));
	*pSize = sizeof(Input);
	return true;
}
