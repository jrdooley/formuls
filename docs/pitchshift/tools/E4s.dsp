S = library("src.lib"); H = library("shifters.lib");
process = S.src : H.psyncLlin(S.srcf0, 512, 4, S.semis);
