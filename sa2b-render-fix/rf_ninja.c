/************************/
/*  Includes            */
/************************/
/****** Core Toolkit ****************************************************************/
#include <samt/core.h>          /* core                                             */
#include <samt/writemem.h>      /* WriteData, WriteJump, WritePointer               */
#include <samt/writeop.h>       /* WriteJump, WriteCall                             */
#include <samt/funchook.h>      /* hookinfo                                         */

/****** System **********************************************************************************/
#include <samt/shinobi/sg_maloc.h>  /* symalloc                                                 */

/****** Ninja ***********************************************************************************/
#include <samt/ninja/ninja.h>       /* ninja                                                    */
#include <samt/ninja/njcontext.h>   /* ninja context                                            */

/****** Soc *************************************************************************/
#include <samt/soc/shader.h>    /* setshader                                        */

/****** Utility *********************************************************************/
#include <samt/util/anyobj.h>   /* ANY_OBJECT                                       */
#include <samt/util/asm.h>      /* asm helper                                       */

/****** Game ************************************************************************/
#include <samt/sonic/motion.h>  /* MOTION_CTRL                                      */
#include <samt/sonic/texture.h> /* texload                                          */

/****** Render Fix ******************************************************************/
#include <rf_core.h>            /* core                                             */
#include <rf_renderstate.h>     /* render state                                     */
#include <rf_njcnk.h>           /* ninja chunk draw                                 */

/****** RF Utility ******************************************************************/
#include <rfu_float.h>          /* replaceflaot                                     */

/****** Self ************************************************************************/
#include <rf_ninja.h>             /* self                                           */
#include <rf_ninja/rj_internal.h> /* children                                       */

/************************/
/*  Data                */
/************************/
/****** Depth Queue *****************************************************************/
Float _rj_depth_queue_near_;
Float _rj_depth_queue_far_;

/************************/
/*  Source              */
/************************/
void
rjSetDepthQueue(Float near, Float far)
{
    _rj_depth_queue_near_ = near;
    _rj_depth_queue_far_  = far;
}

/****** Set Tex (Draw) **************************************************************/
#define SocTexOverrideFlags     DATA_REF(s32, 0x01A557A4)

#define SocTexOverrideAddrU     DATA_REF(s32, 0x01A557A8)
#define SocTexOverrideAddrV     DATA_REF(s32, 0x01A557AC)

#define TexInfoDraw             DATA_REF(TEXTURE_INFO, 0x019341A0)

static void
SetTexForDraw(void)
{
    rjSetTexture2D( FALSE );
}

__declspec(naked)
static void
___SetScreenHook(void)
{
    __asm
    {
        push        eax
        call        njSetScreen // SAMT
        add esp,    4
        retn
    }
}

/****** Chao Shader *****************************************************************/

#define chCnkPList_p                FUNC_PTR(void, __cdecl, (Sint16*, Uint16), 0x0056D7C0)
#define chAttrPList_p               FUNC_PTR(void, __cdecl, (Sint16*, Uint16), 0x0056D9F0)
#define chSetTexture_p              0x0056D660

static void
chCnkPListHook(Sint16* plist, Uint16 vtype)
{
    SetShaderType( SHADER_TYPE_MDL );

    chCnkPList_p(plist, vtype);
}

static void
chAttrPListHook(Sint16* plist, Uint16 vtype)
{
    SetShaderType( SHADER_TYPE_MDL );

    chAttrPList_p(plist, vtype);
}

ASM_FUNC
static void
chSetTexture(Sint16 tid, Sint16 type)
{
    ASM_PUSH(      ASM_ESP(2+0) );
    ASM_MOVE( ecx, ASM_ESP(1+1) );

    ASM_CALL_R( edx, chSetTexture_p );

    ASM_ESP_ADD( 1 );
    ASM_RET( 0 );
}

static mt_hookinfo chSetTextureHookInfo[1];
static void
chSetTextureHook(Sint16 tid, Sint16 type)
{
    void rjSetAlphaMode_Alphatest( void );
    void rjSetAlphaMode_Punchthrough( void );

    if ( rjGetTextureSurface(tid & 0x1FFF)->Type == 14 )
    {
        rjSetAlphaMode(NJD_FBS_SA, NJD_FBD_ISA, RJ_ALPHA_PUNCHTHROUGH);
    }
    else // not 1 bit alpha
    {
        rjSetAlphaMode(NJD_FBS_SA, NJD_FBD_ISA, RJ_ALPHA_ALPHATEST);
    }

    mtHookInfoCall( chSetTextureHookInfo, chSetTexture(tid, type) );
}

ASM_FUNC
static void
___SetTextureHook(Sint16 tid, Sint16 type)
{
    ASM_PUSH( ASM_ESP(1+0) );
    ASM_PUSH( ecx );

    ASM_CALL( chSetTextureHook );

    ASM_ESP_ADD( 2 );
    ASM_RET( 0 );
}

#define ChaoUIElemStart_p           FUNC_PTR(void, __cdecl, (void), 0x00543CE0)

static mt_hookinfo ChaoUIElemStartHookInfo[1];
static void
ChaoUIElemStartHook(void)
{
    SetShaderType( SHADER_TYPE_UI ); // not a typo, just weird

    mtHookInfoCall( ChaoUIElemStartHookInfo, ChaoUIElemStart_p() );
}

#define ChaoUIElemStart2_p          FUNC_PTR(void, __cdecl, (void), 0x00583C60)

static mt_hookinfo ChaoUIElemStart2HookInfo[1];
static void
ChaoUIElemStart2Hook(void)
{
    SetShaderType( SHADER_TYPE_MDL ); // not a typo, just weird

    mtHookInfoCall( ChaoUIElemStart2HookInfo, ChaoUIElemStart2_p() );
}

/****** Init ************************************************************************/
void
RF_NinjaInit(void)
{
    RFD_CoreInit();
    RFD_ChunkInit();
    RJ_TextureInit();
    RFD_PolygonInit();
    RFD_SpriteInit();
    RFD_AlphaBlendInit();
    RJ_ModifierInit();
    RJ_LineInit();
    RJ_BackTextureInit();
    RJ_QuadTexInit();

    /** Replace game's `njSetScreen` with SAMT version **/
    WriteJump(0x0077E980, ___SetScreenHook);

    /** Fix chCnk and Ginja using the wrong multiplication value to convert 0~256
        integer UVs to 0~1. In vanilla, it uses (1/255) **/

    const f64 uvmul_new = (1.0/256.0);

    RFU_ReplaceFloat(0x005A563A, uvmul_new); // chCnk // NJD_CV_D8
    RFU_ReplaceFloat(0x005A591A, uvmul_new); // chCnk // NJD_CV_VN
    RFU_ReplaceFloat(0x005A5C1A, uvmul_new); // chCnk // NJD_CV_VN_D8
    RFU_ReplaceFloat(0x0041BCC1, uvmul_new); // Ginja

    const f64 farclip = 65535.0;

    RFU_ReplaceFloat(0x00458FC5, farclip);
    RFU_ReplaceFloat(0x004EE20A, farclip);
    RFU_ReplaceFloat(0x004EE329, farclip);
    RFU_ReplaceFloat(0x0067C829, farclip);
    RFU_ReplaceFloat(0x006B5BAE, farclip);
    RFU_ReplaceFloat(0x006B602F, farclip);
    RFU_ReplaceFloat(0x00458E63, farclip);
    RFU_ReplaceFloat(0x0044BBD0, farclip);

    /** 2D draw params **/

    WriteJump(0x004291B0, SetTexForDraw);

    /** Set default context **/

    njTextureFilterMode(  NJD_TEXTUREFILTER_BILINEAR );
    njTextureClampMode(   NJD_TEXTURECLAMP_OFF );
    njTextureFlipMode(    NJD_TEXTUREFLIP_OFF );
    njPolygonCullingMode( NJD_POLYGONCULL_SMALL );
    njTextureShadingMode( NJD_TEXSHADING_MODULATEALPHA );

    njMipmapAdjust( 4 );
    njSuperSampleMode( OFF );
    njIgnoreTextureAlphaMode( OFF );

    rjSetDepthQueue( -1800.f, -2000.f );

    rjSetEnvelopeWeightValue( 1.f/255.f );

//  njPolygonCullingSize(0.05f);

    /** Fix chCnk and other Chao draw issues **/

    WriteCall( 0x0056DF29, chCnkPListHook );
    WriteCall( 0x0056DF13, chAttrPListHook );

    mtHookFunc( chSetTextureHookInfo, chSetTexture_p, ___SetTextureHook );

    mtHookFunc( ChaoUIElemStartHookInfo , ChaoUIElemStart_p , ChaoUIElemStartHook );
    mtHookFunc( ChaoUIElemStart2HookInfo, ChaoUIElemStart2_p, ChaoUIElemStart2Hook );

    // vertex buffer size

    if ( _nj_vertex_buf_num_ != 0x1000 )
    {
        syFree( _nj_vertex_buf_ );
    }

    static_assert( sizeof(RJS_VERTEX_BUF) == 64, "Vertex buffer hack no longer needed!" );

    _nj_vertex_buf_     = syMalloc(sizeof(NJS_VERTEX_BUF) * 0x8000);
    _nj_vertex_buf_num_ = 0x8000;
}
