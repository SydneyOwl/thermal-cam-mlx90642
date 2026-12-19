#include "archive.h"
#include <errno.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

_Static_assert(sizeof(prefs_t)==20 && sizeof(media_header_t)==24 && sizeof(sample_t)==1672,
               "Change the file version when layout changes");

static bool album_matches(entry_t entry,album_filter_t filter)
{
    return entry.id && !entry.temporary && (filter==ALBUM_ALL ||
        (entry.video ? filter==ALBUM_VIDEOS : filter==ALBUM_PHOTOS));
}

void archive_list(album_t *album,const entry_t *entries,size_t count)
{
    album->total=0;
    memset(album->files,0,sizeof album->files);
    for (size_t i=0;i<count;++i) album->total+=album_matches(entries[i],album->filter);
    unsigned pages=album_pages(album);
    if (!pages) {
        album->page=0;
        return;
    }
    if (album->page>=pages) album->page=pages-1;
    unsigned skip=album->page*PAGE_SIZE, shown=0;
    for (size_t i=count;i>0 && shown<PAGE_SIZE;--i) {
        entry_t entry=entries[i-1];
        if (!album_matches(entry,album->filter)) continue;
        if (skip) --skip;
        else album->files[shown++]=entry;
    }
}

uint32_t checksum(uint32_t previous,const void *data,size_t bytes)
{
    const uint8_t *p=data;
    uint32_t c=~previous;
    for (size_t i=0;i<bytes;++i) {
        c^=p[i];
        for (int j=0;j<8;++j) c=(c>>1)^((c&1)?0xedb88320u:0);
    }
    return ~c;
}

static media_header_t header(bool video)
{
    media_header_t h={"TH42",1,COLS,ROWS,50,sizeof(sample_t),video?2:1,0,0};
    h.crc=checksum(0,&h,offsetof(media_header_t,crc));
    return h;
}

bool write_header(FILE *file,bool video)
{
    media_header_t h=header(video);
    return fwrite(&h,sizeof h,1,file)==1;
}

bool check_header(FILE *file,bool video)
{
    media_header_t h,expect=header(video);
    return !fseek(file,0,SEEK_SET) && fread(&h,sizeof h,1,file)==1 && !memcmp(&h,&expect,sizeof h);
}

bool read_photo(FILE *file,sample_t *sample,thermal_t *frame)
{
    return check_header(file,false) && fread(sample,sizeof *sample,1,file)==1 && sample_decode(sample,frame);
}

static bool file_missing(const char *path)
{
    struct stat existing;
    return stat(path,&existing)!=0 && errno==ENOENT;
}

static bool recover_photo_data(const char *staged,const char *data,sample_t *sample,thermal_t *frame)
{
    if (!file_missing(data)) return false;
    FILE *file=fopen(staged,"rb");
    if (!file) return false;
    bool valid=read_photo(file,sample,frame) && fgetc(file)==EOF && !ferror(file);
    return fclose(file)==0 && valid && rename(staged,data)==0;
}

static bool recover_photo_image(const char *staged,const char *image)
{
    if (!file_missing(image)) return false;
    FILE *file=fopen(staged,"rb");
    if (!file) return false;
    bool valid=read_bmp(file,NULL);
    return fclose(file)==0 && valid && rename(staged,image)==0;
}

bool photo_recover(const char *staged_data,const char *staged_image,const char *data,const char *image,
                   sample_t *sample,thermal_t *frame)
{
    // A valid THM is sufficient for review even if the BMP write was interrupted.
    bool recovered_data=recover_photo_data(staged_data,data,sample,frame);
    bool recovered_image=recover_photo_image(staged_image,image);
    return recovered_data || recovered_image;
}

void sample_encode(sample_t *p,const app_t *a,const thermal_t *f,uint32_t ms)
{
    p->ms=ms;
    p->prefs=a->prefs;
    p->spot=a->spot;
    p->corner=a->corner;
    p->low=a->prefs.range?a->prefs.low*50:f->low;
    p->high=a->prefs.range?a->prefs.high*50:f->high;
    p->hz=a->hz;
    p->address=a->address;
    p->full=a->full;
    p->frozen=a->frozen;
    memcpy(p->raw,f->raw,sizeof p->raw);
    memcpy(p->valid,f->valid,sizeof p->valid);
    if (f->repaired) for (int i=0;i<PIXELS;++i) {
        // The archive reconstructs overrange cells from the raw words.
        // Keep untrusted raw words from factory defects out of that mask.
        if (!valid_at(f,i) && raw_overrange(p->raw[i]) && !overrange_at(f,i)) p->raw[i]=NO_TEMP;
    }
    p->crc=checksum(0,p,offsetof(sample_t,crc));
}

bool sample_decode(const sample_t *p,thermal_t *f)
{
    if (p->crc!=checksum(0,p,offsetof(sample_t,crc)) || !prefs_valid(&p->prefs) ||
        p->low>=p->high || p->low< -45*50 || p->high>265*50 ||
        p->spot< -1 || p->spot>=PIXELS || p->corner< -1 || p->corner>=PIXELS ||
        (p->spot<0 && p->corner>=0) || p->ms>MOVIE_SEGMENT_MS ||
        p->frozen>1 || p->full>1) return false;
    uint16_t bad[MAX_BAD];
    memset(bad,0xff,sizeof bad);
    int n=0;
    for (int i=0;i<PIXELS;++i) {
        if ((p->valid[i/8]&(1u<<(i%8))) || raw_overrange(p->raw[i])) continue;
        if (n==MAX_BAD) return false;
        bad[n++]=i;
    }
    if (!thermal_process(p->raw,bad,f) || memcmp(p->valid,f->valid,sizeof p->valid)) return false;
    // A fixed range lives in the saved preferences. Keep the reconstructed
    // automatic range ready when the user switches back during review.
    if (!p->prefs.range) {
        f->low=p->low;
        f->high=p->high;
    }
    return true;
}

// 24-bit BGR, bottom-up, 960 bytes per row with no alignment padding.
static const uint8_t bmp[54]={
    'B','M',0x36,0x84,0x03,0,0,0,0,0,54,0,0,0,40,0,0,0,64,1,0,0,240,0,0,0,1,0,24,0
};

bool write_bmp(FILE *file,const uint16_t *pixels)
{
    uint8_t row[WIDTH*3];
    if (fwrite(bmp,sizeof bmp,1,file)!=1) return false;
    for (int y=HEIGHT-1;y>=0;--y) {
        for (int x=0;x<WIDTH;++x) {
            unsigned v=pixels[y*WIDTH+x];
            row[x*3]=(v&31)*255/31;
            row[x*3+1]=((v>>5)&63)*255/63;
            row[x*3+2]=(v>>11)*255/31;
        }
        if (fwrite(row,sizeof row,1,file)!=1) return false;
    }
    return true;
}

bool read_bmp(FILE *file,uint16_t *pixels)
{
    uint8_t row[WIDTH*3];
    if (fread(row,sizeof bmp,1,file)!=1 || memcmp(row,bmp,sizeof bmp)) return false;
    for (int y=HEIGHT-1;y>=0;--y) {
        if (fread(row,sizeof row,1,file)!=1) return false;
        if (!pixels) continue;
        for (int x=0;x<WIDTH;++x)
            pixels[y*WIDTH+x]=((row[x*3+2]&248)<<8)|((row[x*3+1]&252)<<3)|(row[x*3]>>3);
    }
    return fgetc(file)==EOF && !ferror(file);
}

bool write_csv(FILE *file,const sample_t *s)
{
    for (int i=0;i<PIXELS;++i) {
        if (s->valid[i/8]&(1u<<(i%8))) {
            int v=(int16_t)s->raw[i];
            if (fprintf(file,"%s%d.%02d",v<0?"-":"",abs(v)/50,abs(v)%50*2)<0) return false;
        }
        if (fputc((i%COLS==COLS-1)?'\n':',',file)==EOF) return false;
    }
    return true;
}

static bool write_tenths(FILE *file,int value)
{
    return value==INVALID_TENTHS || fprintf(file,"%s%d.%d",value<0 ? "-" : "",abs(value)/10,abs(value)%10)>=0;
}

bool write_comparison_csv(FILE *file,const point_comparison_t *comparison)
{
    if ((unsigned)comparison->pixel[0]>=PIXELS || (unsigned)comparison->pixel[1]>=PIXELS) return false;
    if (fputs("a_row,a_col,a_temperature_c,b_row,b_col,b_temperature_c,b_minus_a_c\n",file)==EOF)
        return false;
    for (int i=0;i<2;++i) {
        int pixel=comparison->pixel[i];
        if (fprintf(file,"%d,%d,",pixel/COLS+1,pixel%COLS+1)<0 ||
            !write_tenths(file,comparison->tenths[i]) || fputc(',',file)==EOF)
            return false;
    }
    return write_tenths(file,comparison->difference) && fputc('\n',file)!=EOF;
}

bool write_trend_csv(FILE *file,const trend_t *trend,trend_source_t source)
{
    static const char *const names[]={"center","spot","region_mean","frame_max"};
    if ((unsigned)source>=sizeof names/sizeof *names || !trend_bounds(trend,NULL,NULL)) return false;
    if (fputs("seconds_from_latest,temperature_c,source\n",file)==EOF) return false;
    for (int i=TREND_POINTS-(int)trend->count;i<TREND_POINTS;++i) {
        if (fprintf(file,"%d,",i-(TREND_POINTS-1))<0) return false;
        if (!write_tenths(file,trend->values[i])) return false;
        if (fprintf(file,",%s\n",names[source])<0) return false;
    }
    return true;
}



// A recording may end mid-write. Only expose complete records ending at a
// verified CRC boundary, and validate each interior frame again on access.
bool movie_read(FILE *fp,unsigned index,sample_t *s)
{
    if (index>1000000u) return false;
    long offset=(long)sizeof(media_header_t)+(long)index*(long)sizeof(*s);
    return !fseek(fp,offset,SEEK_SET) && fread(s,sizeof *s,1,fp)==1 && s->ms<=MOVIE_SEGMENT_MS &&
           s->crc==checksum(0,s,offsetof(sample_t,crc));
}

bool movie_find(FILE *fp,unsigned count,unsigned *index,bool reverse,sample_t *sample)
{
    unsigned current=*index;
    while (current<count) {
        if (movie_read(fp,current,sample)) {
            *index=current;
            return true;
        }
        if (reverse && current==0) break;
        current=reverse ? current-1 : current+1;
    }
    return false;
}

unsigned movie_count(FILE *fp,sample_t *last)
{
    if (!check_header(fp,true) || fseek(fp,0,SEEK_END)) return 0;
    long length=ftell(fp);
    if (length<(long)(sizeof(media_header_t)+sizeof(sample_t))) return 0;
    unsigned n=(length-sizeof(media_header_t))/sizeof(sample_t);
    if (n>1000000u) return 0;
    for (int i=0;i<64 && n;++i,--n)
        if (movie_read(fp,n-1,last)) return n;
    return 0;
}

bool movie_seek(FILE *fp,unsigned count,uint32_t ms,unsigned *index,sample_t *s)
{
    if (!count) return false;
    unsigned l=0,r=count,best=count;
    while (l<r) {
        unsigned m=l+(r-l)/2;
        unsigned found=m;
        if (!movie_find(fp,r,&found,false,s)) r=m;
        else if (s->ms<ms) l=found+1;
        else { best=found; r=m; }
    }
    // Like the healthy-file seek, a target past the end selects the last frame.
    *index=best<count ? best : count-1;
    return movie_find(fp,count,index,true,s);
}
