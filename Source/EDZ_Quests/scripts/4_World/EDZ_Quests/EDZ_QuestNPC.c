class EDZ_QEmoteCB extends HumanCommandActionCallback
{
}
class EDZ_QuestNPC extends SurvivorBase
{
protected float m_EDZ_TargetYaw;
protected bool m_EDZ_Turning;
protected bool m_EDZ_HidHands;
protected float m_EDZ_WalkX;
protected float m_EDZ_WalkZ;
protected int m_EDZ_WalkSpeed;
void EDZ_QuestNPC()
{
RegisterNetSyncVariableFloat("m_EDZ_WalkX", 0, 65536, 2);
RegisterNetSyncVariableFloat("m_EDZ_WalkZ", 0, 65536, 2);
RegisterNetSyncVariableInt("m_EDZ_WalkSpeed", 0, 3);
}
override bool IsInventoryVisible()
{
return false;
}
override bool CanBeSkinned()
{
return false;
}
override bool CanDisplayCargo()
{
return false;
}
override bool CanReceiveItemIntoHands(EntityAI item_to_hands)
{
return EDZ_QuestServerAPI.Impl().IsDressing();
}
override bool CanReceiveItemIntoCargo(EntityAI item)
{
return false;
}
override void CommandHandler(float pDt, int pCurrentCommandID, bool pCurrentCommandFinished)
{
if (!IsAlive())
{
if (pCurrentCommandID != DayZPlayerConstants.COMMANDID_DEATH)
StartCommand_Death(DayZPlayerConstants.DEATH_DEFAULT, 0, DayZPlayerCommandDeathCallback);
return;
}
EDZ_QWalkCommand walk = EDZ_QWalkCommand.Cast(GetCommand_Script());
if (m_EDZ_WalkSpeed > 0 && !GetCommand_Action())
{
if (!walk)
{
walk = EDZ_QWalkCommand.Cast(StartCommand_ScriptInst(EDZ_QWalkCommand));
m_EDZ_Turning = false;
}
if (walk)
walk.EDZ_Set(Vector(m_EDZ_WalkX, 0, m_EDZ_WalkZ), m_EDZ_WalkSpeed);
return;
}
if (walk)
{
StartCommand_Move();
return;
}
if (pCurrentCommandID == DayZPlayerConstants.COMMANDID_NONE || pCurrentCommandFinished)
StartCommand_Move();
if (m_EDZ_Turning && GetGame().IsServer() && !GetCommand_Action())
{
vector o = GetOrientation();
float diff = m_EDZ_TargetYaw - o[0];
while (diff > 180)
diff -= 360;
while (diff < -180)
diff += 360;
float step = 200 * pDt;
if (Math.AbsFloat(diff) <= step)
{
o[0] = m_EDZ_TargetYaw;
m_EDZ_Turning = false;
}
else if (diff > 0)
o[0] = o[0] + step;
else
o[0] = o[0] - step;
SetOrientation(o);
}
}
override void OnScheduledTick(float deltaTime)
{
}
override string GetDisplayName()
{
if (!GetGame().IsDedicatedServer())
{
string n = EDZ_QuestClientAPI.Impl().NpcNameAt(GetPosition());
if (n != "")
return n;
}
return super.GetDisplayName();
}
void EDZ_FaceTowards(vector pos)
{
vector d = pos - GetPosition();
d[1] = 0;
if (d.Length() < 0.3)
return;
vector a = d.VectorToAngles();
EDZ_FaceYaw(a[0]);
}
void EDZ_WalkTo(vector target, int speed)
{
m_EDZ_WalkX = target[0];
m_EDZ_WalkZ = target[2];
m_EDZ_WalkSpeed = speed;
m_EDZ_Turning = false;
SetSynchDirty();
}
void EDZ_StopWalking()
{
if (m_EDZ_WalkSpeed == 0)
return;
m_EDZ_WalkSpeed = 0;
m_EDZ_Turning = false;
SetSynchDirty();
}
bool EDZ_IsWalking()
{
return m_EDZ_WalkSpeed > 0;
}
void EDZ_FaceYaw(float yaw)
{
m_EDZ_TargetYaw = yaw;
m_EDZ_Turning = true;
}
bool EDZ_IsEmoting()
{
if (GetCommand_Action())
return true;
if (GetCommandModifier_Action())
return true;
return false;
}
bool EDZ_PlayEmote(EDZ_QEmote e)
{
if (!e || !IsAlive() || EDZ_IsEmoting())
return false;
if (e.FullBody)
{
if (e.HideHands && GetItemInHands())
{
TryHideItemInHands(true);
m_EDZ_HidHands = true;
}
m_EDZ_Turning = false;
HumanCommandActionCallback fb = StartCommand_Action(e.Command, EDZ_QEmoteCB, e.StanceMask);
if (fb)
return true;
return false;
}
HumanCommandActionCallback mod = AddCommandModifier_Action(e.Command, EDZ_QEmoteCB);
if (mod)
return true;
return false;
}
void EDZ_EndEmote()
{
HumanCommandActionCallback cb = GetCommand_Action();
if (!cb)
cb = GetCommandModifier_Action();
if (cb)
cb.InternalCommand(DayZPlayerConstants.CMD_ACTIONINT_END);
if (m_EDZ_HidHands)
{
m_EDZ_HidHands = false;
GetGame().GetCallQueue(CALL_CATEGORY_SYSTEM).CallLater(this.EDZ_ShowHands, 1200, false);
}
}
void EDZ_ShowHands()
{
if (GetItemInHands())
TryHideItemInHands(false);
}
}
class EDZ_QuestNPC_Boris extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Cyril extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Denis extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Elias extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Francis extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Guo extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Hassan extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Indar extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Jose extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Kaito extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Lewis extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Manua extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Niki extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Oliver extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Peter extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Quinn extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Rolf extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Seth extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Taiki extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Baty extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Eva extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Frida extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Gabi extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Helga extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Irena extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Judy extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Keiko extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Linda extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Lina extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Maria extends EDZ_QuestNPC {}
class EDZ_QuestNPC_Naomi extends EDZ_QuestNPC {}
class EDZ_QuestBoard extends House
{
override string GetDisplayName()
{
if (!GetGame().IsDedicatedServer())
{
string n = EDZ_QuestClientAPI.Impl().NpcNameAt(GetPosition());
if (n != "")
return n;
}
return super.GetDisplayName();
}
}
