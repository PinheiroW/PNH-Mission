class EDZ_QWalkCommand extends HumanCommandScript
{
protected Human m_Human;
protected vector m_Target;
protected int m_Speed;
protected int m_VarSpeed = -1;
protected int m_VarDir = -1;
protected float m_Current;
void EDZ_QWalkCommand(Human pHuman)
{
m_Human = pHuman;
HumanAnimInterface hai = pHuman.GetAnimInterface();
if (hai)
{
m_VarSpeed = hai.BindVariableFloat("MovementSpeed");
m_VarDir = hai.BindVariableFloat("MovementDirection");
}
}
void EDZ_Set(vector target, int speed)
{
m_Target = target;
m_Speed = speed;
}
override int GetCurrentMovement()
{
if (m_Current >= 1.5)
return DayZPlayerConstants.MOVEMENT_RUN;
if (m_Current > 0)
return DayZPlayerConstants.MOVEMENT_WALK;
return DayZPlayerConstants.MOVEMENT_IDLE;
}
override void PreAnimUpdate(float pDt)
{
vector d = m_Target - m_Human.GetPosition();
d[1] = 0;
float dist = d.Length();
float want = 0;
if (m_Speed > 0 && dist > 0.6)
{
want = m_Speed;
if (dist < 2.5)
want = 1;
float yaw = -Math.Atan2(d[0], d[2]);
PreAnim_SetFilteredHeading(yaw, 0.25, 2.5);
}
if (want > m_Current)
m_Current = Math.Min(want, m_Current + 3 * pDt);
else if (want < m_Current)
m_Current = Math.Max(want, m_Current - 4 * pDt);
if (m_VarSpeed >= 0)
PreAnim_SetFloat(m_VarSpeed, m_Current);
if (m_VarDir >= 0)
PreAnim_SetFloat(m_VarDir, 0);
}
override void PrePhysUpdate(float pDt)
{
}
override bool PostPhysUpdate(float pDt)
{
return true;
}
}
