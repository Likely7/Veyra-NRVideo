#include <chiaki/packetstats.h>
#include <stdio.h>
int main(void){
 ChiakiPacketStats s; uint64_t r,l;
 if(chiaki_packet_stats_init(&s)!=CHIAKI_ERR_SUCCESS)return 1;
 s.seq_min=65534;s.seq_max=65534;
 chiaki_packet_stats_push_seq(&s,65535);
 chiaki_packet_stats_push_seq(&s,0);
 chiaki_packet_stats_get(&s,true,&r,&l);
 if(r!=2||l!=0)return 2;
 chiaki_packet_stats_push_seq(&s,2);
 chiaki_packet_stats_get(&s,false,&r,&l);
 if(r!=1||l!=1)return 3;
 chiaki_packet_stats_push_seq(&s,2);
 chiaki_packet_stats_push_seq(&s,2);
 chiaki_packet_stats_get(&s,true,&r,&l);
 if(r!=3||l!=0)return 4;
 chiaki_packet_stats_get(&s,false,&r,&l);
 if(r||l)return 5;
 chiaki_packet_stats_push_generation(&s,10,3);
 chiaki_packet_stats_get(&s,false,&r,&l);
 if(r!=10||l!=3)return 6;
 chiaki_packet_stats_fini(&s);puts("packet stats passed");return 0;
}
