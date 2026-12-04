/************************/
/*  Includes            */
/************************/
/****** Core Toolkit ****************************************************************/
#include <samt/core.h>      /* core                                                 */

/****** Ninja ***********************************************************************/
#include <samt/ninja/ninja.h> /* ninja                                              */

/****** Render Fix ******************************************************************/
#include <rf_core.h>        /* core                                                 */
#include <rf_renderstate.h> /* render state                                         */
#include <rf_light.h>

/****** Self ************************************************************************/
#include <rf_ninja/rj_cnk/rjcnk_internal.h> /* parent & siblings                    */

/************************/
/*  Macro               */
/************************/
/****** Sqrt ************************************************************************/
#define INVSQR(x)               ((1.f/x) * (1.f/x))
#define SQR(x)                  ((x) * (x))

#define VALPHA_CUTOFF           (0xFF)

/************************/
/*  Structures          */
/************************/
/****** Vlist Function **************************************************************/
typedef struct
{
    Uint16 vattr;
    Uint16 njflag;

    void (*fnVlist)( const CNK_VERTEX_HEAD* restrict vhead, RJS_VERTEX_BUF* restrict vbuf );
}
RJS_VLIST_ENTRY;

/************************/
/*  Source              */
/************************/
/****** Transform *******************************************************************/
static inline void
rjCnkGetVlistPos(NJS_POINT3* dst, const NJS_POINT3* src)
{
    njCalcPoint(NULL, src, dst);
}

static inline void
rjCnkGetVlistNrm(NJS_VECTOR* dst, const NJS_VECTOR* src)
{
    njCalcVector(NULL, src, dst);
}

static inline void
rjCnkGetVlistCol(NJS_BGRA* dst, const NJS_BGRA* src)
{
    *dst = *src;
}

static inline void
rjCnkGetVlistSpc(NJS_BGRA* dst, const NJS_BGRA* src)
{
    *dst = *src;
}

/****** Lights **********************************************************************/
static Float
rjCnkCalcLightIntensity(int light, const RJS_VERTEX_BUF* restrict vbuf)
{
    const RJS_LIGHT* p_lite = &_rj_lights_[light];

    switch ( p_lite->mode )
    {
        case RJ_LIGHT_MD_DIR:
        {
            return njInnerProduct( &vbuf->nrm, &p_lite->v ) * p_lite->inten;
        }
        case RJ_LIGHT_MD_POINT: POINT:
        {
            NJS_VECTOR v =
            {
                p_lite->p.x - vbuf->pos.x,
                p_lite->p.y - vbuf->pos.y,
                p_lite->p.z - vbuf->pos.z
            };

            if ( p_lite->far != 0.f )
            {
                const Float dist = njScalor2(&v) - p_lite->near;

                Float dist_inten = 1.f + (p_lite->far * dist);

                if ( dist_inten < 0.f )
                {
                    return 0.f;
                }

                dist_inten = MIN(dist_inten, 1.f);

                njUnitVector(&v);

                return njInnerProduct( &vbuf->nrm, &v ) * p_lite->inten * dist_inten;
            }
            else // no distance calcs
            {
                njUnitVector(&v);

                return njInnerProduct( &vbuf->nrm, &v ) * p_lite->inten;
            }
        }
        case RJ_LIGHT_MD_SPOT:
        {
            if ( p_lite->oang == 0.f )
            {
                goto POINT;
            }

            NJS_VECTOR v =
            {
                p_lite->p.x - vbuf->pos.x,
                p_lite->p.y - vbuf->pos.y,
                p_lite->p.z - vbuf->pos.z
            };

            Float dist_inten;

            if ( p_lite->far != 0.f )
            {
                const Float dist = njScalor2(&v) - p_lite->near;

                dist_inten = 1.f + (p_lite->far * dist);

                if ( dist_inten < 0.f )
                {
                    return 0.f;
                }

                dist_inten = MIN(dist_inten, 1.f);
            }
            else // no distance calcs
            {
                dist_inten = 1.f;
            }

            njUnitVector(&v);

            Float angle = (1.f - ( ( njInnerProduct( &v, &p_lite->v ) * 0.5f ) + 0.5f )) - p_lite->iang;

            Float angle_inten = 1.f + (angle * p_lite->oang);

            if ( angle_inten < 0.f )
            {
                return 0.f;
            }

            angle_inten = MIN(angle_inten, 1.f);

            return njInnerProduct( &vbuf->nrm, &v ) * p_lite->inten * dist_inten * angle_inten;
        }
    }

    return 0.f;
}

void
rjCnkVertexCalculateIntensity(RJS_VERTEX_BUF* restrict vbuf)
{
    const Uint32 litesw = _rj_light_sw_;

    if ( litesw & (1<<RJ_LIGHT_1) )
    {
        vbuf->inten[0] = rjCnkCalcLightIntensity(0, vbuf);
    }

    if ( litesw & (1<<RJ_LIGHT_2) )
    {
        vbuf->inten[1] = rjCnkCalcLightIntensity(1, vbuf);
    }

    if ( litesw & (1<<RJ_LIGHT_3) )
    {
        vbuf->inten[2] = rjCnkCalcLightIntensity(2, vbuf);
    }

    if ( litesw & (1<<RJ_LIGHT_4) )
    {
        vbuf->inten[3] = rjCnkCalcLightIntensity(3, vbuf);
    }

    if ( litesw & (1<<RJ_LIGHT_5) )
    {
        vbuf->inten[4] = rjCnkCalcLightIntensity(4, vbuf);
    }

    if ( litesw & (1<<RJ_LIGHT_6) )
    {
        vbuf->inten[5] = rjCnkCalcLightIntensity(5, vbuf);
    }
}

/************************************************************************************/
/*
*   Get Attribute
*/
/****** VN32 ************************************************************************/
static inline void
rjCnkGetVlistVNX(NJS_VECTOR* dst, const CNK_VNX* src)
{
    dst->x = CNK_GET_VNX(src->x);
    dst->y = CNK_GET_VNX(src->y);
    dst->z = CNK_GET_VNX(src->z);
}

/****** Get Color Component *********************************************************/
static inline Uint8
rjCnkGetColor(Int val, Int nbit)
{
    const Int ib = (8 - nbit);

    // original ninja code
//  return (Uint8) ( (val & (0xFF >> ib)) << ib );

    return (Uint8) ( (val << ib) | (val >> (nbit-ib)) );
}

/****** Diffuse Color ***************************************************************/
static inline void
rjCnkGetVlistD5(NJS_BGRA* restrict dst, const CNK_565* restrict src)
{
    dst->b = rjCnkGetColor(src->b, 5);
    dst->g = rjCnkGetColor(src->g, 6);
    dst->r = rjCnkGetColor(src->r, 5);
    dst->a = 0xFF;
}

static inline void
rjCnkGetVlistD4(NJS_BGRA* restrict dst, const CNK_4444* restrict src)
{
    dst->b = rjCnkGetColor(src->b, 4);
    dst->g = rjCnkGetColor(src->g, 4);
    dst->r = rjCnkGetColor(src->r, 4);
    dst->a = rjCnkGetColor(src->a, 4);
}

static inline void
rjCnkGetVlistDI(NJS_BGRA* restrict dst, const Uint16* restrict src)
{
    const Uint32 inten = ((*src >> 8) * 0x00'01'01'01) | 0xFF'00'00'00;

    *dst = BITCAST(NJS_BGRA, inten);
}

/****** Specular Color **************************************************************/
static inline void
rjCnkGetVlistS5(NJS_BGRA* restrict dst, const CNK_565* restrict src)
{
    dst->b = rjCnkGetColor(src->b, 5);
    dst->g = rjCnkGetColor(src->g, 6);
    dst->r = rjCnkGetColor(src->r, 5);
    dst->a = 0x00;
}

static inline void
rjCnkGetVlistSI(NJS_BGRA* restrict dst, const Uint16* restrict src)
{
    const Uint32 inten = ((*src >> 8) * 0x00'01'01'01);

    *dst = BITCAST(NJS_BGRA, inten);
}

/************************************************************************************/
/*
*   Calculate Vertex Chunk
*/
/****** Static **********************************************************************/
static void
rjCnkVertex1(const CNK_VERTEX_HEAD* restrict vhead, RJS_VERTEX_BUF* restrict vbuf)
{
    /** Read vertex header **/
    const int           nb_vertex = vhead->nbindeces;
    const CNK_VERTEX_UF* p_vertex = (void*) vhead->d;

    /** Populate vertex buffer **/
    RJS_VERTEX_BUF* restrict p_vbuf = vbuf;

    for (int i = 0; i < nb_vertex; ++i, ++p_vertex, ++p_vbuf)
    {
        rjCnkGetVlistPos(&p_vbuf->pos, &p_vertex->pos);
    }
}

static void
rjCnkVertexVNSH(const CNK_VERTEX_HEAD* restrict vhead, RJS_VERTEX_BUF* restrict vbuf)
{
    /** Read vertex header **/
    const int              nb_vertex = vhead->nbindeces;
    const CNK_VERTEX_VN_SH* p_vertex = (void*) vhead->d;

    /** Populate vertex buffer **/
    RJS_VERTEX_BUF* restrict p_vbuf = vbuf;

    for (int i = 0; i < nb_vertex; ++i, ++p_vertex, ++p_vbuf)
    {
        rjCnkGetVlistPos(&p_vbuf->pos, &p_vertex->pos);
        rjCnkGetVlistNrm(&p_vbuf->nrm, &p_vertex->nrm);

        rjCnkVertexCalculateIntensity(p_vbuf);
    }
}

static void
rjCnkVertex(const CNK_VERTEX_HEAD* restrict vhead, RJS_VERTEX_BUF* restrict vbuf)
{
    /** Read vertex header **/
    const int        nb_vertex = vhead->nbindeces;
    const CNK_VERTEX* p_vertex = (void*) vhead->d;

    /** Populate vertex buffer **/
    RJS_VERTEX_BUF* restrict p_vbuf = vbuf;

    for (int i = 0; i < nb_vertex; ++i, ++p_vertex, ++p_vbuf)
    {
        rjCnkGetVlistPos(&p_vbuf->pos, &p_vertex->pos);
    }
}

static void
rjCnkVertexD8(const CNK_VERTEX_HEAD* restrict vhead, RJS_VERTEX_BUF* restrict vbuf)
{
    /** Read vertex header **/
    const int           nb_vertex = vhead->nbindeces;
    const CNK_VERTEX_D8* p_vertex = (void*) vhead->d;

    /** Populate vertex buffer **/
    RJS_VERTEX_BUF* restrict p_vbuf = vbuf;

    bool valpha = false;

    for (int i = 0; i < nb_vertex; ++i, ++p_vertex, ++p_vbuf)
    {
        rjCnkGetVlistPos(&p_vbuf->pos, &p_vertex->pos);
        rjCnkGetVlistCol(&p_vbuf->col, &p_vertex->col);

        if ( p_vertex->col.a < VALPHA_CUTOFF )
        {
            valpha = true;
        }
    }

    _rj_cnk_context_.valpha = valpha;
}

static void
rjCnkVertexVN(const CNK_VERTEX_HEAD* restrict vhead, RJS_VERTEX_BUF* restrict vbuf)
{
    /** Read vertex header **/
    const int           nb_vertex = vhead->nbindeces;
    const CNK_VERTEX_VN* p_vertex = (void*) vhead->d;

    /** Populate vertex buffer **/
    RJS_VERTEX_BUF* restrict p_vbuf = vbuf;

    for (int i = 0; i < nb_vertex; ++i, ++p_vertex, ++p_vbuf)
    {
        rjCnkGetVlistPos(&p_vbuf->pos, &p_vertex->pos);
        rjCnkGetVlistNrm(&p_vbuf->nrm, &p_vertex->nrm);

        rjCnkVertexCalculateIntensity(p_vbuf);
    }
}

static void
rjCnkVertexVND8(const CNK_VERTEX_HEAD* restrict vhead, RJS_VERTEX_BUF* restrict vbuf)
{
    /** Read vertex header **/
    const int              nb_vertex = vhead->nbindeces;
    const CNK_VERTEX_VN_D8* p_vertex = (void*) vhead->d;

    /** Populate vertex buffer **/
    RJS_VERTEX_BUF* restrict p_vbuf = vbuf;

    bool valpha = false;

    for (int i = 0; i < nb_vertex; ++i, ++p_vertex, ++p_vbuf)
    {
        rjCnkGetVlistPos(&p_vbuf->pos, &p_vertex->pos);
        rjCnkGetVlistNrm(&p_vbuf->nrm, &p_vertex->nrm);
        rjCnkGetVlistCol(&p_vbuf->col, &p_vertex->col);

        if ( p_vertex->col.a != 0x80 )
        {
            valpha = true;
        }

        rjCnkVertexCalculateIntensity(p_vbuf);
    }

    _rj_cnk_context_.valpha = valpha;
}

static void
rjCnkVertexD8S8(const CNK_VERTEX_HEAD* restrict vhead, RJS_VERTEX_BUF* restrict vbuf)
{
    /** Read vertex header **/
    const int              nb_vertex = vhead->nbindeces;
    const CNK_VERTEX_D8_S8* p_vertex = (void*) vhead->d;

    /** Populate vertex buffer **/
    RJS_VERTEX_BUF* restrict p_vbuf = vbuf;

    bool valpha = false;

    for (int i = 0; i < nb_vertex; ++i, ++p_vertex, ++p_vbuf)
    {
        rjCnkGetVlistPos(&p_vbuf->pos, &p_vertex->pos);
        rjCnkGetVlistCol(&p_vbuf->col, &p_vertex->col);
        rjCnkGetVlistSpc(&p_vbuf->spc, &p_vertex->spc);

        if ( p_vertex->col.a < VALPHA_CUTOFF )
        {
            valpha = true;
        }
    }

    _rj_cnk_context_.valpha = valpha;
}

static void
rjCnkVertexVNX(const CNK_VERTEX_HEAD* restrict vhead, RJS_VERTEX_BUF* restrict vbuf)
{
    /** Read vertex header **/
    const int            nb_vertex = vhead->nbindeces;
    const CNK_VERTEX_VNX* p_vertex = (void*) vhead->d;

    /** Populate vertex buffer **/
    RJS_VERTEX_BUF* restrict p_vbuf = vbuf;

    for (int i = 0; i < nb_vertex; ++i, ++p_vertex, ++p_vbuf)
    {
        NJS_VECTOR vect;

        rjCnkGetVlistVNX(&vect, &p_vertex->nrm);

        rjCnkGetVlistPos(&p_vbuf->pos, &p_vertex->pos);
        rjCnkGetVlistNrm(&p_vbuf->nrm, &vect);

        rjCnkVertexCalculateIntensity(p_vbuf);
    }
}

static void
rjCnkVertexVNXD8(const CNK_VERTEX_HEAD* restrict vhead, RJS_VERTEX_BUF* restrict vbuf)
{
    /** Read vertex header **/
    const int               nb_vertex = vhead->nbindeces;
    const CNK_VERTEX_VNX_D8* p_vertex = (void*) vhead->d;

    /** Populate vertex buffer **/
    RJS_VERTEX_BUF* restrict p_vbuf = vbuf;

    bool valpha = false;

    for (int i = 0; i < nb_vertex; ++i, ++p_vertex, ++p_vbuf)
    {
        NJS_VECTOR vect;

        rjCnkGetVlistVNX(&vect, &p_vertex->nrm);

        rjCnkGetVlistPos(&p_vbuf->pos, &p_vertex->pos);
        rjCnkGetVlistNrm(&p_vbuf->nrm, &vect);
        rjCnkGetVlistCol(&p_vbuf->col, &p_vertex->col);

        if ( p_vertex->col.a < 0xFF )
        {
            valpha = true;
        }

        rjCnkVertexCalculateIntensity(p_vbuf);
    }

    _rj_cnk_context_.valpha = valpha;
}

static void
rjCnkVertexVNX1(const CNK_VERTEX_HEAD* restrict vhead, RJS_VERTEX_BUF* restrict vbuf)
{
    /** Read vertex header **/
    const int               nb_vertex = vhead->nbindeces;
    const CNK_VERTEX_VNX_UF* p_vertex = (void*) vhead->d;

    /** Populate vertex buffer **/
    RJS_VERTEX_BUF* restrict p_vbuf = vbuf;

    for (int i = 0; i < nb_vertex; ++i, ++p_vertex, ++p_vbuf)
    {
        NJS_VECTOR vect;

        rjCnkGetVlistVNX(&vect, &p_vertex->nrm);

        rjCnkGetVlistPos(&p_vbuf->pos, &p_vertex->pos);
        rjCnkGetVlistNrm(&p_vbuf->nrm, &vect);

        rjCnkVertexCalculateIntensity(p_vbuf);
    }
}

static void
rjCnkVertexVN1(const CNK_VERTEX_HEAD* restrict vhead, RJS_VERTEX_BUF* restrict vbuf)
{
    /** Read vertex header **/
    const int              nb_vertex = vhead->nbindeces;
    const CNK_VERTEX_VN_UF* p_vertex = (void*) vhead->d;

    /** Populate vertex buffer **/
    RJS_VERTEX_BUF* restrict p_vbuf = vbuf;

    for (int i = 0; i < nb_vertex; ++i, ++p_vertex, ++p_vbuf)
    {
        rjCnkGetVlistPos(&p_vbuf->pos, &p_vertex->pos);
        rjCnkGetVlistNrm(&p_vbuf->nrm, &p_vertex->nrm);

        rjCnkVertexCalculateIntensity(p_vbuf);
    }
}

static void
rjCnkVertexNF(const CNK_VERTEX_HEAD* restrict vhead, RJS_VERTEX_BUF* restrict vbuf)
{
    /* get envelope weight value */
    const Float envelope_wval = _rj_envelope_weight_value_;

    /** Read vertex header **/
    const Sint32        nb_vertex = vhead->nbindeces;
    const CNK_VERTEX_NF* p_vertex = (void*) vhead->d;
    const Sint32            wstat = vhead->wstat;

    /** Populate vertex buffer **/

    for (int i = 0; i < nb_vertex; ++i, ++p_vertex)
    {
        NJS_POINT3 pos;
        rjCnkGetVlistPos(&pos, &p_vertex->pos);

        RJS_VERTEX_BUF* restrict p_vbuf = &vbuf[ p_vertex->i ];

        const Float mul = (Float)p_vertex->w * envelope_wval;

        pos.x *= mul;
        pos.y *= mul;
        pos.z *= mul;

        switch (wstat)
        {
            case CNK_WEIGHT_START:
            {
                p_vbuf->pos = pos;
                break;
            }
            case CNK_WEIGHT_MIDDLE:
            case CNK_WEIGHT_END:
            {
                p_vbuf->pos.x += pos.x;
                p_vbuf->pos.y += pos.y;
                p_vbuf->pos.z += pos.z;
                break;
            }
        }
    }
}

static void
rjCnkVertexVNNF(const CNK_VERTEX_HEAD* restrict vhead, RJS_VERTEX_BUF* restrict vbuf)
{
    /* get envelope weight value */
    const Float envelope_wval = _rj_envelope_weight_value_;

    /** Read vertex header **/
    const Sint32           nb_vertex = vhead->nbindeces;
    const CNK_VERTEX_VN_NF* p_vertex = (void*) vhead->d;
    const Sint32               wstat = vhead->wstat;

    /** Populate vertex buffer **/

    for (int i = 0; i < nb_vertex; ++i, ++p_vertex)
    {
        NJS_POINT3 pos;
        NJS_VECTOR nrm;
        rjCnkGetVlistPos(&pos, &p_vertex->pos);
        rjCnkGetVlistNrm(&nrm, &p_vertex->nrm);

        /** Apply weights **/
        RJS_VERTEX_BUF* restrict p_vbuf = &vbuf[ p_vertex->i ];

        const Float mul = (Float)p_vertex->w * envelope_wval;

        pos.x *= mul;
        pos.y *= mul;
        pos.z *= mul;

        nrm.x *= mul;
        nrm.y *= mul;
        nrm.z *= mul;

        switch (wstat)
        {
            case CNK_WEIGHT_START:
            {
                p_vbuf->pos = pos;
                p_vbuf->nrm = nrm;
                break;
            }
            case CNK_WEIGHT_MIDDLE:
            {
                p_vbuf->pos.x += pos.x;
                p_vbuf->pos.y += pos.y;
                p_vbuf->pos.z += pos.z;

                p_vbuf->nrm.x += nrm.x;
                p_vbuf->nrm.y += nrm.y;
                p_vbuf->nrm.z += nrm.z;
                break;
            }
            case CNK_WEIGHT_END:
            {
                p_vbuf->pos.x += pos.x;
                p_vbuf->pos.y += pos.y;
                p_vbuf->pos.z += pos.z;

                p_vbuf->nrm.x += nrm.x;
                p_vbuf->nrm.y += nrm.y;
                p_vbuf->nrm.z += nrm.z;

                rjCnkVertexCalculateIntensity(p_vbuf);
                break;
            }
        }
    }
}

static void
rjCnkVertexNFD8(const CNK_VERTEX_HEAD* restrict vhead, RJS_VERTEX_BUF* restrict vbuf)
{
    /* get envelope weight value */
    const Float envelope_wval = _rj_envelope_weight_value_;

    /** Read vertex header **/
    const Sint32           nb_vertex = vhead->nbindeces;
    const CNK_VERTEX_NF_D8* p_vertex = (void*) vhead->d;
    const Sint32               wstat = vhead->wstat;

    /** Populate vertex buffer **/

    bool valpha = false;

    for (int i = 0; i < nb_vertex; ++i)
    {
        NJS_POINT3 pos;
        rjCnkGetVlistPos(&pos, &p_vertex->pos);

        RJS_VERTEX_BUF* restrict p_vbuf = &vbuf[ p_vertex->i ];

        const Float mul = (Float)p_vertex->w * envelope_wval;

        pos.x *= mul;
        pos.y *= mul;
        pos.z *= mul;

        switch (wstat)
        {
            case CNK_WEIGHT_START:
            {
                p_vbuf->pos = pos;
                break;
            }
            case CNK_WEIGHT_MIDDLE:
            {
                p_vbuf->pos.x += pos.x;
                p_vbuf->pos.y += pos.y;
                p_vbuf->pos.z += pos.z;
                break;
            }
            case CNK_WEIGHT_END:
            {
                p_vbuf->pos.x += pos.x;
                p_vbuf->pos.y += pos.y;
                p_vbuf->pos.z += pos.z;

                rjCnkGetVlistCol(&p_vbuf->col, &p_vertex->col); // read color only for end verteces

                if ( p_vertex->col.a < VALPHA_CUTOFF )
                {
                    valpha = true;
                }
                break;
            }
        }

        ++p_vertex;
    }

    _rj_cnk_context_.valpha = valpha;
}

static void
rjCnkVertexS5(const CNK_VERTEX_HEAD* restrict vhead, RJS_VERTEX_BUF* restrict vbuf)
{
    /** Read vertex header **/
    const int           nb_vertex = vhead->nbindeces;
    const CNK_VERTEX_S5* p_vertex = (void*) vhead->d;

    /** Populate vertex buffer **/
    RJS_VERTEX_BUF* restrict p_vbuf = vbuf;

    for (int i = 0; i < nb_vertex; ++i, ++p_vertex, ++p_vbuf)
    {
        rjCnkGetVlistPos(&p_vbuf->pos, &p_vertex->pos);
        rjCnkGetVlistD5( &p_vbuf->col, &p_vertex->col);
        rjCnkGetVlistS5( &p_vbuf->spc, &p_vertex->spc);

        rjCnkVertexCalculateIntensity(p_vbuf);
    }
}

static void
rjCnkVertexS4(const CNK_VERTEX_HEAD* restrict vhead, RJS_VERTEX_BUF* restrict vbuf)
{
    /** Read vertex header **/
    const int           nb_vertex = vhead->nbindeces;
    const CNK_VERTEX_S4* p_vertex = (void*) vhead->d;

    /** Populate vertex buffer **/
    RJS_VERTEX_BUF* restrict p_vbuf = vbuf;

    for (int i = 0; i < nb_vertex; ++i, ++p_vertex, ++p_vbuf)
    {
        rjCnkGetVlistPos(&p_vbuf->pos, &p_vertex->pos);
        rjCnkGetVlistD4( &p_vbuf->col, &p_vertex->col);
        rjCnkGetVlistS5( &p_vbuf->spc, &p_vertex->spc);

        rjCnkVertexCalculateIntensity(p_vbuf);
    }
}

static void
rjCnkVertexIN(const CNK_VERTEX_HEAD* restrict vhead, RJS_VERTEX_BUF* restrict vbuf)
{
    /** Read vertex header **/
    const int           nb_vertex = vhead->nbindeces;
    const CNK_VERTEX_IN* p_vertex = (void*) vhead->d;

    /** Populate vertex buffer **/
    RJS_VERTEX_BUF* restrict p_vbuf = vbuf;

    for (int i = 0; i < nb_vertex; ++i, ++p_vertex, ++p_vbuf)
    {
        rjCnkGetVlistPos(&p_vbuf->pos, &p_vertex->pos);
        rjCnkGetVlistDI( &p_vbuf->col, &p_vertex->col);
        rjCnkGetVlistSI( &p_vbuf->spc, &p_vertex->spc);

        rjCnkVertexCalculateIntensity(p_vbuf);
    }
}

static void
rjCnkVertexVNS5(const CNK_VERTEX_HEAD* restrict vhead, RJS_VERTEX_BUF* restrict vbuf)
{
    /** Read vertex header **/
    const int              nb_vertex = vhead->nbindeces;
    const CNK_VERTEX_VN_S5* p_vertex = (void*) vhead->d;

    /** Populate vertex buffer **/
    RJS_VERTEX_BUF* restrict p_vbuf = vbuf;

    for (int i = 0; i < nb_vertex; ++i, ++p_vertex, ++p_vbuf)
    {
        rjCnkGetVlistPos(&p_vbuf->pos, &p_vertex->pos);
        rjCnkGetVlistNrm(&p_vbuf->nrm, &p_vertex->nrm);
        rjCnkGetVlistD5( &p_vbuf->col, &p_vertex->col);
        rjCnkGetVlistS5( &p_vbuf->spc, &p_vertex->spc);

        rjCnkVertexCalculateIntensity(p_vbuf);
    }
}

static void
rjCnkVertexVNS4(const CNK_VERTEX_HEAD* restrict vhead, RJS_VERTEX_BUF* restrict vbuf)
{
    /** Read vertex header **/
    const int              nb_vertex = vhead->nbindeces;
    const CNK_VERTEX_VN_S4* p_vertex = (void*) vhead->d;

    /** Populate vertex buffer **/
    RJS_VERTEX_BUF* restrict p_vbuf = vbuf;

    for (int i = 0; i < nb_vertex; ++i, ++p_vertex, ++p_vbuf)
    {
        rjCnkGetVlistPos(&p_vbuf->pos, &p_vertex->pos);
        rjCnkGetVlistNrm(&p_vbuf->nrm, &p_vertex->nrm);
        rjCnkGetVlistD4( &p_vbuf->col, &p_vertex->col);
        rjCnkGetVlistS5( &p_vbuf->spc, &p_vertex->spc);

        rjCnkVertexCalculateIntensity(p_vbuf);
    }
}

static void
rjCnkVertexVNIN(const CNK_VERTEX_HEAD* restrict vhead, RJS_VERTEX_BUF* restrict vbuf)
{
    /** Read vertex header **/
    const int              nb_vertex = vhead->nbindeces;
    const CNK_VERTEX_VN_IN* p_vertex = (void*) vhead->d;

    /** Populate vertex buffer **/
    RJS_VERTEX_BUF* restrict p_vbuf = vbuf;

    for (int i = 0; i < nb_vertex; ++i, ++p_vertex, ++p_vbuf)
    {
        rjCnkGetVlistPos(&p_vbuf->pos, &p_vertex->pos);
        rjCnkGetVlistNrm(&p_vbuf->nrm, &p_vertex->nrm);
        rjCnkGetVlistDI( &p_vbuf->col, &p_vertex->col);
        rjCnkGetVlistSI( &p_vbuf->spc, &p_vertex->spc);

        rjCnkVertexCalculateIntensity(p_vbuf);
    }
}

/************************************************************************************/
/*
*   VList Functions List
*/
/****** Functions *******************************************************************/
static const RJS_VLIST_ENTRY _rj_vlist_funcs_[NJD_CV_NF_D8 - NJD_VERTOFF + 1] =
{
    /*
    *   SH4 Optimized
    */
    [ NJD_CV_SH - NJD_VERTOFF ] = 
    {
        .vattr   = RJD_CVT_P,
        .njflag  = FALSE,
        .fnVlist = rjCnkVertex1,
    },
    [ NJD_CV_VN_SH - NJD_VERTOFF ] =
    {
        .vattr   = RJD_CVT_PN,
        .njflag  = FALSE,
        .fnVlist = rjCnkVertexVNSH,
    },
    /*
    *   Chunk Vertex
    */
    [ NJD_CV - NJD_VERTOFF ] =
    {
        .vattr   = RJD_CVT_P,
        .njflag  = FALSE,
        .fnVlist = rjCnkVertex,
    },
    [ NJD_CV_D8 - NJD_VERTOFF ] =
    {
        .vattr   = RJD_CVT_PC,
        .njflag  = FALSE,
        .fnVlist = rjCnkVertexD8,
    },
    [ NJD_CV_UF - NJD_VERTOFF ] =
    {
        .vattr   = RJD_CVT_P,
        .njflag  = FALSE,
        .fnVlist = rjCnkVertex1,
    },
    [ NJD_CV_NF - NJD_VERTOFF ] =
    {
        .vattr   = RJD_CVT_P,
        .njflag  = TRUE,
        .fnVlist = rjCnkVertexNF,
    },
    [ NJD_CV_S5 - NJD_VERTOFF ] =
    {
        .vattr   = RJD_CVT_PCS,
        .njflag  = FALSE,
        .fnVlist = rjCnkVertexS5,
    },
    [ NJD_CV_S4 - NJD_VERTOFF ] =
    {
        .vattr   = RJD_CVT_PCS,
        .njflag  = FALSE,
        .fnVlist = rjCnkVertexS4,
    },
    [ NJD_CV_IN - NJD_VERTOFF ] =
    {
        .vattr   = RJD_CVT_PCS,
        .njflag  = FALSE,
        .fnVlist = rjCnkVertexIN,
    },
    /*
    *   Chunk Vertex Normals
    */
    [ NJD_CV_VN - NJD_VERTOFF ] =
    {
        .vattr   = RJD_CVT_PN,
        .njflag  = FALSE,
        .fnVlist = rjCnkVertexVN,
    },
    [ NJD_CV_VN_D8 - NJD_VERTOFF ] =
    {
        .vattr   = RJD_CVT_PNC|RJD_CVF_VND8,
        .njflag  = FALSE,
        .fnVlist = rjCnkVertexVND8,
    },
    [ NJD_CV_VN_UF - NJD_VERTOFF ] =
    {
        .vattr   = RJD_CVT_PN,
        .njflag  = FALSE,
        .fnVlist = rjCnkVertexVN1,
    },
    [ NJD_CV_VN_NF - NJD_VERTOFF ] =
    {
        .vattr   = RJD_CVT_PN,
        .njflag  = TRUE,
        .fnVlist = rjCnkVertexVNNF,
    },
    [ NJD_CV_VN_S5 - NJD_VERTOFF ] =
    {
        .vattr   = RJD_CVT_PNCS,
        .njflag  = FALSE,
        .fnVlist = rjCnkVertexVNS5,
    },
    [ NJD_CV_VN_S4 - NJD_VERTOFF ] =
    {
        .vattr   = RJD_CVT_PNCS,
        .njflag  = FALSE,
        .fnVlist = rjCnkVertexVNS4,
    },
    [ NJD_CV_VN_IN - NJD_VERTOFF ] =
    {
        .vattr   = RJD_CVT_PNCS,
        .njflag  = FALSE,
        .fnVlist = rjCnkVertexVNIN,
    },
    /*
    *   Chunk Vertex Normals32 (VNX)
    */
    [ NJD_CV_VNX - NJD_VERTOFF ] =
    {
        .vattr   = RJD_CVT_PN,
        .njflag  = FALSE,
        .fnVlist = rjCnkVertexVNX,
    },
    [ NJD_CV_VNX_D8 - NJD_VERTOFF ] =
    {
        .vattr   = RJD_CVT_PNC,
        .njflag  = FALSE,
        .fnVlist = rjCnkVertexVNXD8,
    },
    [ NJD_CV_VNX_UF - NJD_VERTOFF ] =
    {
        .vattr   = RJD_CVT_PN,
        .njflag  = FALSE,
        .fnVlist = rjCnkVertexVNX1,
    },
    /*
    *   Chunk Vertex Ninja2
    */
    [ NJD_CV_D8_S8 - NJD_VERTOFF ] =
    {
        .vattr   = RJD_CVT_PCS,
        .njflag  = FALSE,
        .fnVlist = rjCnkVertexD8S8,
    },
    [ NJD_CV_NF_D8 - NJD_VERTOFF ] =
    {
        .vattr   = RJD_CVT_PC,
        .njflag  = TRUE,
        .fnVlist = rjCnkVertexNFD8,
    },
};

/************************************************************************************/
/*
*   Calculate VList
*/
/****** Extern **********************************************************************/
Sint32
rjCnkVList(const Sint32* restrict pVList, RJS_VERTEX_BUF* restrict vbuf)
{
    const bool multi = ( _rj_cnk_context_.func & RFRS_CNKFUNCMD_MULTIBIT );

    // Get Chunk Control vertex attribute flags
    const Uint16 vattr_and = (_rj_cnk_ctrl_flag_ & RJD_CNK_CTRL_MASK_VTX) >> RJD_CNK_CTRL_SHIFT_VTX;

    // Start Vlist
    const Sint32* vlist = pVList;

    for ( ; ; )
    {
        const CNK_VERTEX_HEAD* restrict p_vhead = (void*)vlist;

        // If end offset, stop
        if ( p_vhead->head == NJD_ENDOFF )
        {
            break;
        }

        const i32 voff = (p_vhead->head - NJD_VERTOFF);

        if ( voff >= ARYLEN(_rj_vlist_funcs_) )
        {
            return CNK_RETN_CLIP;
        }

        // Get function for this vlist chunk
        const RJS_VLIST_ENTRY* restrict p_vfunc = &_rj_vlist_funcs_[voff];

        // Multi draw variants don't support vertex types with no normals, so clip them
        if ( multi && !(p_vfunc->vattr & RJD_CVF_NORMAL) )
        {
            return CNK_RETN_CLIP;
        }

        // Verteces are calculated sequentially (excluding weights, which can do arbitrary
        // vertices per vlist index) into the vertex buffer starting from this offset.

        // Get the vertex buffer offset for this vlist.
        RJS_VERTEX_BUF* restrict p_vbuf = &vbuf[ p_vhead->indexoffset ];

        // Set vertex attrs and buffer
        _rj_cnk_context_.vattr  = (p_vfunc->vattr & vattr_and); // excludes VND8 flag
        _rj_cnk_context_.vnd8   = (p_vfunc->vattr & RJD_CVF_VND8);
        _rj_cnk_context_.valpha = false;

        p_vfunc->fnVlist(p_vhead, p_vbuf);

        // Calculate the depth queue (fading at distance)
        rjCnkCalculateDepthQueue(p_vhead, p_vbuf, p_vfunc->njflag);

        // next vertex chunk
        vlist += p_vhead->size + CNK_VERTOFF_SIZE_ADD;
    }

    // End Vlist, OK!
    return CNK_RETN_OK;
}
