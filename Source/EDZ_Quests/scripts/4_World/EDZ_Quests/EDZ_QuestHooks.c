class EDZ_ActionTalkQuestNPC: ActionInteractBase
{
void EDZ_ActionTalkQuestNPC()
{
m_CommandUID = DayZPlayerConstants.CMD_ACTIONMOD_INTERACTONCE;
m_StanceMask = DayZPlayerConstants.STANCEMASK_ERECT | DayZPlayerConstants.STANCEMASK_CROUCH;
m_Text = "Conversar";
}
override void CreateConditionComponents()
{
m_ConditionItem = new CCINone;
m_ConditionTarget = new CCTCursor(UAMaxDistances.DEFAULT);
}
override bool ActionCondition(PlayerBase player, ActionTarget target, ItemBase item)
{
if (!target)
return false;
Object o = target.GetObject();
return o && o.IsInherited(EDZ_QuestNPC);
}
override void OnExecuteClient(ActionData action_data)
{
super.OnExecuteClient(action_data);
EDZ_QuestClientAPI.Impl().OpenMenu("");
}
}
class EDZ_ActionReadQuestBoard: EDZ_ActionTalkQuestNPC
{
void EDZ_ActionReadQuestBoard()
{
m_Text = "Ler";
}
override bool ActionCondition(PlayerBase player, ActionTarget target, ItemBase item)
{
if (!target)
return false;
Object o = target.GetObject();
if (!o)
o = target.GetParent();
if (!o)
return false;
if (o.IsInherited(EDZ_QuestBoard))
{
m_Text = "Ler";
return true;
}
if (GetGame().IsDedicatedServer())
return EDZ_QuestServerAPI.Impl().IsStaticGiver(o);
string prompt = EDZ_QuestClientAPI.Impl().StaticGiverPrompt(o.GetPosition());
if (prompt == "")
return false;
m_Text = prompt;
return true;
}
}
#ifdef EXPANSIONMODQUESTS
modded class ExpansionActionOpenQuestMenu
{
override bool ActionCondition(PlayerBase player, ActionTarget target, ItemBase item)
{
if (target)
{
Object o = target.GetObject();
if (!o)
o = target.GetParent();
if (o)
{
if (GetGame().IsDedicatedServer())
{
if (EDZ_QuestServerAPI.Impl().IsStaticGiver(o))
return false;
}
else if (EDZ_QuestClientAPI.Impl().StaticGiverPrompt(o.GetPosition()) != "")
return false;
}
}
return super.ActionCondition(player, target, item);
}
}
#endif
modded class ActionConstructor
{
override void RegisterActions(TTypenameArray actions)
{
super.RegisterActions(actions);
actions.Insert(EDZ_ActionTalkQuestNPC);
actions.Insert(EDZ_ActionReadQuestBoard);
}
}
modded class PlayerBase
{
override void SetActions(out TInputActionMap InputActionMap)
{
super.SetActions(InputActionMap);
AddAction(EDZ_ActionTalkQuestNPC, InputActionMap);
AddAction(EDZ_ActionReadQuestBoard, InputActionMap);
}
override void OnRPC(PlayerIdentity sender, int rpc_type, ParamsReadContext ctx)
{
super.OnRPC(sender, rpc_type, ctx);
if (rpc_type != EDZ_QConst.RPC_ID)
return;
if (GetGame().IsServer() && GetGame().IsMultiplayer())
EDZ_QuestServerAPI.Impl().OnRPC(this, sender, ctx);
else
EDZ_QuestClientAPI.Impl().OnRPC(ctx);
}
override void EEKilled(Object killer)
{
super.EEKilled(killer);
if (GetGame().IsServer() && GetGame().IsMultiplayer())
EDZ_QuestServerAPI.Impl().OnKill(killer, this);
}
override void OnVehicleSeatDriverEnter()
{
super.OnVehicleSeatDriverEnter();
if (GetGame().IsServer() && GetGame().IsMultiplayer())
EDZ_QuestServerAPI.Impl().OnDrive(this);
}
}
modded class ZombieBase
{
override void EEKilled(Object killer)
{
super.EEKilled(killer);
if (GetGame().IsServer() && GetGame().IsMultiplayer())
EDZ_QuestServerAPI.Impl().OnKill(killer, this);
}
}
modded class AnimalBase
{
override void EEKilled(Object killer)
{
super.EEKilled(killer);
if (GetGame().IsServer() && GetGame().IsMultiplayer())
EDZ_QuestServerAPI.Impl().OnKill(killer, this);
}
}
modded class ActionContinuousBase
{
override void OnFinishProgress(ActionData action_data)
{
super.OnFinishProgress(action_data);
if (GetGame().IsServer())
EDZ_QuestServerAPI.Impl().OnAction(action_data);
}
}
modded class AnimatedActionBase
{
override void OnAnimationEvent(ActionData action_data)
{
bool was = false;
if (action_data)
was = action_data.m_WasExecuted;
super.OnAnimationEvent(action_data);
if (GetGame().IsServer() && action_data && !was && action_data.m_WasExecuted && !IsInherited(ActionContinuousBase))
EDZ_QuestServerAPI.Impl().OnAction(action_data);
}
}
modded class PluginRecipesManager
{
override void PerformRecipeServer(int id, ItemBase item_a, ItemBase item_b, PlayerBase player)
{
super.PerformRecipeServer(id, item_a, item_b, player);
if (GetGame().IsServer() && GetGame().IsMultiplayer() && item_a && item_b && player && id >= 0 && id < m_RecipeList.Count() && m_RecipeList[id])
{
TStringArray results = new TStringArray;
if (id >= 0 && id < m_RecipeList.Count())
{
RecipeBase rb = m_RecipeList[id];
if (rb)
{
for (int r = 0; r < rb.m_NumberOfResults; r++)
results.Insert(rb.m_ItemsToCreate[r]);
}
}
EDZ_QuestServerAPI.Impl().OnCraft(player, GetRecipeName(id), results);
}
}
}
