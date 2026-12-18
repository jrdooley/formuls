S = library("src.lib"); H = library("shifters.lib");
process = S.src : H.psyncL(S.srcf0, 1024, 2, S.semis);
